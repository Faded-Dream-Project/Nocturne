/*
    nc_core.c - library lifecycle, main loop, timing, logging
*/

#include "nc_internal.h"

#include <stdio.h>
#include <stdlib.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h> // Sleep() for the frame limiter
#endif

#ifdef __EMSCRIPTEN__
#include <emscripten.h> // emscripten_sleep() for the frame limiter
#endif

NcState nc = {0}; // single global state, zero-initialized

static NcLogLevel nc_log_level = NC_LOG_INFO;

//----------------------------------------------------------------------------------
// Logging
//----------------------------------------------------------------------------------

void nc_set_log_level(NcLogLevel level)
{
    nc_log_level = level;
}

void nc__log_raw(NcLogLevel level, const char *fmt, va_list args)
{
    if (level < nc_log_level || nc_log_level == NC_LOG_NONE)
        return;

    static const char *names[] = { "[ALL]: ", "[DEBUG]: ", "[INFO]: ", "[WARN]: ", "[ERROR]: ", "" };

    FILE *out = (level >= NC_LOG_ERROR) ? stderr : stdout;
    fprintf(out, "Nocturne %s", names[level > NC_LOG_NONE ? NC_LOG_NONE : level]);
    vfprintf(out, fmt, args);
    fprintf(out, "\n");
    fflush(out);
}

void nc_log(NcLogLevel level, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    nc__log_raw(level, fmt, args);
    va_end(args);
}

//----------------------------------------------------------------------------------
// Window lifecycle
//----------------------------------------------------------------------------------

// Track framebuffer size so the GL viewport can follow it exactly (HiDPI).
static void nc__framebuffer_size_callback(GLFWwindow *window, int width, int height)
{
    (void)window;
    nc.fb_width = width;
    nc.fb_height = height;
}

// Track client-area size (also fires for user resizes through the window manager).
static void nc__window_size_callback(GLFWwindow *window, int width, int height)
{
    (void)window;
    nc.window_width = width;
    nc.window_height = height;
}

bool nc_open_window(int width, int height, const char *title)
{
    if (nc.ready)
        return true; // already running; opening twice is not an error

    glfwSetErrorCallback(nc__glfw_error_callback);

    if (!glfwInit())
    {
        nc_log(NC_LOG_ERROR, "nc_open_window: GLFW initialization failed");
        return false;
    }
    nc.initialized = true;

    // Which window system is actually serving us? Logged so mixed
    // X11/Wayland setups (and CI runs) can see the active backend.
    {
        int platform = glfwGetPlatform();
        const char *backend = "unknown";
        if (platform == GLFW_PLATFORM_X11)
            backend = "x11";
        else if (platform == GLFW_PLATFORM_WAYLAND)
            backend = "wayland";
        else if (platform == GLFW_PLATFORM_WIN32)
            backend = "win32";
        else if (platform == GLFW_PLATFORM_COCOA)
            backend = "cocoa";
        else if (platform == GLFW_PLATFORM_NULL)
            backend = "web"; // the web build's GLFW-compatible shim
        nc_log(NC_LOG_INFO, "windowing backend: %s", backend);
    }

    // Default hints: legacy-compatible desktop OpenGL context (2.1+).
    // No version request means the driver gives us the newest compatible
    // profile, which is everywhere on Linux/Windows desktop GL.
    GLFWwindow *window = glfwCreateWindow(width, height, title ? title : "Nocturne", NULL, NULL);
    if (!window)
    {
        nc_log(NC_LOG_ERROR, "nc_open_window: could not create a %dx%d window", width, height);
        glfwTerminate();
        nc.initialized = false;
        return false;
    }
    nc.window = window;

    glfwSetFramebufferSizeCallback(window, nc__framebuffer_size_callback);
    glfwSetWindowSizeCallback(window, nc__window_size_callback);
    glfwSetJoystickCallback(nc__glfw_joystick_callback);
    glfwSetScrollCallback(window, nc__glfw_scroll_callback); // wheel deltas

    glfwMakeContextCurrent(window);
    glfwGetWindowSize(window, &nc.window_width, &nc.window_height);
    glfwGetFramebufferSize(window, &nc.fb_width, &nc.fb_height);

    if (!nc__gl_load())
    {
        nc_log(NC_LOG_ERROR, "nc_open_window: OpenGL function loading failed");
        nc_close_window();
        return false;
    }

    nc__draw2d_init(); // 2D renderer: shaders, batch buffers, white texture
    nc__draw3d_init(); // 3D renderer: shader, lights, primitive meshes
    nc__shader_init(); // custom shader registry + render-target state

    // Timing defaults: 60 FPS manual frame pacing, vsync off.
    glfwSwapInterval(0);
    nc.vsync = false;
    nc.target_fps = 60;
    nc.frame_wait = 1.0 / 60.0;
    nc.time_prev_frame = glfwGetTime();
    nc.fps = 0;
    nc.fps_counter = 0;
    nc.fps_time_start = nc.time_prev_frame;
    nc.frame_time = 0.0f;
    nc.should_close = false;

    // Initial input state: everything released, no wheel movement.
    for (int i = 0; i < NC_KEY_COUNT; i++)
        nc.keys_current[i] = nc.keys_previous[i] = false;
    for (int i = 0; i < NC_MOUSE_BUTTON_COUNT; i++)
        nc.mouse_current[i] = nc.mouse_previous[i] = false;
    nc.wheel_accum_y = 0.0f;
    nc.wheel_accum_x = 0.0f;
    nc.wheel_frame_y = 0.0f;
    nc.wheel_frame_x = 0.0f;
    nc.mouse_x = 0.0f;
    nc.mouse_y = 0.0f;

    nc.ready = true;
    nc_log(NC_LOG_INFO, "window %dx%d ready (Nocturne v%s)", width, height, NC_VERSION_STRING);
    return true;
}

void nc_close_window(void)
{
    if (!nc.initialized)
        return;

    nc__flush_batch(); // submit anything still pending before tearing down GL
    nc__shader_shutdown(); // custom shaders + render-target state
    nc__draw3d_shutdown();
    nc__draw2d_shutdown();
    nc__stats_reset(); // no frame is pending anymore

    nc.ready = false;
    nc.window = NULL;
    glfwTerminate(); // destroys the window too and resets all callbacks
    memset(&nc, 0, sizeof(nc)); // back to a clean slate
    nc_log(NC_LOG_INFO, "window closed");
}

bool nc_window_should_close(void)
{
    if (!nc.ready)
        return true; // no window: let user loops terminate immediately

    // Combine our flag with the platform one so Alt-F4 and the title bar X work.
    return nc.should_close || glfwWindowShouldClose(nc.window);
}

void nc_set_window_should_close(bool should_close)
{
    if (nc.ready)
        nc.should_close = should_close;
}

//----------------------------------------------------------------------------------
// Main loop
//----------------------------------------------------------------------------------

void nc_begin_drawing(void)
{
    if (!nc.ready)
        return;

    nc__draw2d_begin_frame(); // reset projection/blend/scissor for the frame
    nc__poll_input();
}

// Sleep for the given amount of seconds with sub-millisecond accuracy:
// sleep the bulk of the wait (nanosleep, or Sleep on Windows where the
// clock granularity is ~1 ms), then spin the last fraction so we do not
// systematically overshoot the frame budget.
static void nc__wait_frame(double seconds)
{
    if (seconds <= 0.0)
        return;

    // Keep ~0.5 ms of headroom out of the sleep for the spin phase.
    double bulk = seconds - 0.0005;

#ifdef __EMSCRIPTEN__
    // The browser owns the main thread: yield through the event loop
    // instead of sleeping and spinning (which would freeze the page).
    // This is what makes the plain blocking game-loop API work under
    // -sASYNCIFY; see the `web` target in the Makefile.
    if (bulk > 0.0)
        emscripten_sleep((unsigned int)(bulk * 1000.0));
    return;
#endif

#ifdef _WIN32
    if (bulk > 0.0)
        Sleep((DWORD)(bulk * 1000.0));
#else
    if (bulk > 0.0)
    {
        struct timespec req;
        req.tv_sec = (time_t)bulk;
        req.tv_nsec = (long)((bulk - (double)req.tv_sec) * 1e9);
        nanosleep(&req, NULL);
    }
#endif

    double deadline = glfwGetTime() + 0.0006;
    while (glfwGetTime() < deadline)
    {
        // busy wait
    }
}

void nc_end_drawing(void)
{
    if (!nc.ready)
        return;

    // A texture mode left open would hide everything after it; close it
    // with a warning so the frame still reaches the screen.
    if (nc__texture_mode_active())
    {
        nc_log(NC_LOG_WARNING, "texture mode was left open at nc_end_drawing; closed");
        nc_end_texture_mode();
    }

    nc__flush_batch(); // pending draws must reach the screen before swap
    glfwSwapBuffers(nc.window);

    // Frame pacing: without vsync, wait until this frame lasted 1/target_fps.
    double now = glfwGetTime();
    if (!nc.vsync && nc.target_fps > 0)
    {
        double target_end = nc.time_prev_frame + nc.frame_wait;
        if (now < target_end)
            nc__wait_frame(target_end - now);
    }

    // Timing bookkeeping.
    now = glfwGetTime();
    nc.frame_time = (float)(now - nc.time_prev_frame);
    nc.time_prev_frame = now;

    // FPS measurement over ~0.5 s windows.
    nc.fps_counter++;
    if (now - nc.fps_time_start >= 0.5)
    {
        nc.fps = (int)((double)nc.fps_counter / (now - nc.fps_time_start) + 0.5);
        nc.fps_counter = 0;
        nc.fps_time_start = now;
    }

    // Note: pressed/released edges are NOT committed here anymore. The
    // next frame's nc_begin_drawing() poll does it (see nc__poll_input),
    // so the edges stay readable for the entire frame.
}

void nc_set_target_fps(int fps)
{
    if (fps < 0)
        fps = 0;
    nc.target_fps = fps;
    nc.frame_wait = (fps > 0) ? 1.0 / (double)fps : 0.0;
}

int nc_get_fps(void)
{
    return nc.fps;
}

float nc_get_frame_time(void)
{
    return nc.frame_time;
}

double nc_get_time(void)
{
    return nc.ready ? glfwGetTime() : 0.0;
}

void nc_set_vsync(bool on)
{
    if (!nc.ready)
        return;
    nc.vsync = on;
    glfwSwapInterval(on ? 1 : 0);
}

//----------------------------------------------------------------------------------
// Shared file loading
//----------------------------------------------------------------------------------

unsigned char *nc__read_file(const char *path, int *out_size)
{
    FILE *file = fopen(path, "rb");
    if (file == NULL)
    {
        nc_log(NC_LOG_ERROR, "nc__read_file: cannot open %s", path);
        return NULL;
    }

    fseek(file, 0, SEEK_END);
    long size = ftell(file);
    fseek(file, 0, SEEK_SET);
    if (size <= 0)
    {
        nc_log(NC_LOG_ERROR, "nc__read_file: %s is empty or unreadable", path);
        fclose(file);
        return NULL;
    }

    unsigned char *data = (unsigned char *)malloc((size_t)size);
    if (data == NULL || fread(data, 1, (size_t)size, file) != (size_t)size)
    {
        nc_log(NC_LOG_ERROR, "nc__read_file: failed reading %s", path);
        free(data);
        fclose(file);
        return NULL;
    }

    fclose(file);
    if (out_size)
        *out_size = (int)size;
    return data;
}

//----------------------------------------------------------------------------------
// GLFW callbacks
//----------------------------------------------------------------------------------

void nc__glfw_error_callback(int code, const char *description)
{
    nc_log(NC_LOG_ERROR, "GLFW error %d: %s", code, description ? description : "(no description)");
}
