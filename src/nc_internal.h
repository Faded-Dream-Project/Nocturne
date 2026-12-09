/*
    nc_internal.h - shared state and internal API of Nocturne

    Internal only; never installed, never included by users.
    Internal functions are prefixed nc__ (double underscore).
*/

#ifndef NC_INTERNAL_H
#define NC_INTERNAL_H

// POSIX APIs used by the library (nanosleep for frame pacing, dlopen for the
// GL loader, ...). Must come before any libc header is pulled in. Every
// Nocturne source file includes this header first.
#define _POSIX_C_SOURCE 200809L

#include <stdarg.h>
#include <string.h>

#define GLFW_INCLUDE_NONE // we load OpenGL ourselves, do not pull system GL headers
#include <GLFW/glfw3.h>

#include "nocturne.h"

//----------------------------------------------------------------------------------
// Global state
//----------------------------------------------------------------------------------

typedef struct NcState {
    // Window / context
    GLFWwindow *window;
    int window_width;             // client-area size in screen coordinates
    int window_height;
    int fb_width;                 // framebuffer size (differs on HiDPI)
    int fb_height;
    bool should_close;
    bool initialized;             // glfwInit succeeded
    bool ready;                   // window + GL context ready

    // Timing
    double time_prev_frame;       // time of the previous nc_end_drawing
    float frame_time;             // seconds between the last two frames
    double frame_wait;           // seconds to sleep for target FPS (1/fps)
    int target_fps;               // 0 = unlimited (default 60)
    bool vsync;
    int fps;                      // measured
    int fps_counter;              // frames since last FPS update
    double fps_time_start;

    // Input - keyboard
    bool keys_current[NC_KEY_COUNT];
    bool keys_previous[NC_KEY_COUNT];

    // Input - mouse
    bool mouse_current[NC_MOUSE_BUTTON_COUNT];
    bool mouse_previous[NC_MOUSE_BUTTON_COUNT];
    float mouse_x, mouse_y;
    float wheel_accum_y, wheel_accum_x; // filled by the scroll callback
    float wheel_frame_y, wheel_frame_x; // values reported for the current frame
} NcState;

// The one and only Nocturne state. All public functions go through this.
extern NcState nc;

//----------------------------------------------------------------------------------
// nc_core.c
//----------------------------------------------------------------------------------

void nc__log_raw(NcLogLevel level, const char *fmt, va_list args);

//----------------------------------------------------------------------------------
// nc_input.c
//----------------------------------------------------------------------------------

// Poll all input devices and refresh frame edge states. Called by
// nc_begin_drawing().
void nc__poll_input(void);

// GLFW->NcKey translation table.
int nc__key_from_glfw(int glfw_key);

// GLFW callbacks (registered by nc_open_window).
void nc__glfw_scroll_callback(GLFWwindow *window, double xoffset, double yoffset);
void nc__glfw_error_callback(int code, const char *description);

//----------------------------------------------------------------------------------
// nc_gl.c
//----------------------------------------------------------------------------------

// Load OpenGL functions through GLFW. Must be called with a current context.
// Returns false if essential functions are missing.
bool nc__gl_load(void);

#endif // NC_INTERNAL_H
