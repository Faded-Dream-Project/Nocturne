/*
    nc_window.c - window properties (title, size, position)
*/

#include "nc_internal.h"

#ifdef NC_NATIVE
// A native fullscreen drawable is sized by its owner.
void nc_set_window_title(const char *title) { (void)title; }
void nc_set_window_size(int w, int h) { (void)w; (void)h; }
void nc_set_window_position(int x, int y) { (void)x; (void)y; }
#else
void nc_set_window_title(const char *title)
{
    if (nc.ready && title)
        glfwSetWindowTitle(nc.window, title);
}

void nc_set_window_size(int width, int height)
{
    if (!nc.ready || width <= 0 || height <= 0)
        return;
    glfwSetWindowSize(nc.window, width, height);
    nc.window_width = width;
    nc.window_height = height;
}

void nc_set_window_position(int x, int y)
{
    if (nc.ready)
        glfwSetWindowPos(nc.window, x, y);
}

#endif

int nc_get_window_width(void)
{
    return nc.ready ? nc.window_width : 0;
}

int nc_get_window_height(void)
{
    return nc.ready ? nc.window_height : 0;
}

int nc_get_framebuffer_width(void)
{
    return nc.ready ? nc.fb_width : 0;
}

int nc_get_framebuffer_height(void)
{
    return nc.ready ? nc.fb_height : 0;
}

NcVec2 nc_get_window_scale(void)
{
    NcVec2 scale = {0};
    if (!nc.ready)
        return scale;
#if defined(__EMSCRIPTEN__) || defined(NC_NATIVE)
    if (nc.window_width > 0 && nc.window_height > 0)
        scale = nc_vec2((float)nc.fb_width / nc.window_width, (float)nc.fb_height / nc.window_height);
#else
    glfwGetWindowContentScale(nc.window, &scale.x, &scale.y);
#endif
    return scale;
}

NcRect nc_get_letterbox_rect(int width, int height, bool integer_scale)
{
    if (!nc.ready || width <= 0 || height <= 0 || nc.window_width <= 0 || nc.window_height <= 0)
        return (NcRect){0};
    float sx = (float)nc.window_width / width;
    float sy = (float)nc.window_height / height;
    float scale = sx < sy ? sx : sy;
    if (integer_scale && scale >= 1.0f)
        scale = (float)(int)scale;
    float w = width * scale, h = height * scale;
    float x = (nc.window_width - w) * 0.5f, y = (nc.window_height - h) * 0.5f;
    if (integer_scale && scale >= 1.0f)
        return (NcRect){ (float)(int)x, (float)(int)y, w, h };
    return (NcRect){ x, y, w, h };
}

NcVec2 nc_window_to_virtual(NcVec2 point, int width, int height, bool integer_scale)
{
    NcRect dst = nc_get_letterbox_rect(width, height, integer_scale);
    if (dst.width <= 0 || dst.height <= 0)
        return (NcVec2){0};
    return nc_vec2((point.x - dst.x) * width / dst.width, (point.y - dst.y) * height / dst.height);
}

// Monitor lists can change on hotplug. Never cache GLFWmonitor pointers.
#if !defined(__EMSCRIPTEN__) && !defined(NC_NATIVE)
static GLFWmonitor *nc__monitor_at(int index)
{
    if (!nc.ready || index < 0)
        return NULL;
    int count = 0;
    GLFWmonitor **list = glfwGetMonitors(&count);
    return list && index < count ? list[index] : NULL;
}
#endif

int nc_get_monitor_count(void)
{
    int count = 0;
#if !defined(__EMSCRIPTEN__) && !defined(NC_NATIVE)
    if (nc.ready)
        glfwGetMonitors(&count);
#endif
    return count;
}

NcMonitorInfo nc_get_monitor_info(int index)
{
    NcMonitorInfo info = {0};
#if !defined(__EMSCRIPTEN__) && !defined(NC_NATIVE)
    GLFWmonitor *monitor = nc__monitor_at(index);
    const GLFWvidmode *mode = monitor ? glfwGetVideoMode(monitor) : NULL;
    if (mode)
    {
        info.width = mode->width;
        info.height = mode->height;
        info.refresh_rate = mode->refreshRate;
        glfwGetMonitorContentScale(monitor, &info.scale.x, &info.scale.y);
    }
#else
    (void)index;
#endif
    return info;
}

bool nc_is_window_fullscreen(void)
{
#if !defined(__EMSCRIPTEN__) && !defined(NC_NATIVE)
    return nc.ready && glfwGetWindowMonitor(nc.window) != NULL;
#elif defined(NC_NATIVE)
    return nc.ready;
#else
    return false;
#endif
}

bool nc_set_window_fullscreen(bool enabled, int monitor)
{
#if !defined(__EMSCRIPTEN__) && !defined(NC_NATIVE)
    if (!nc.ready)
        return false;
    if (enabled)
    {
        GLFWmonitor *screen = nc__monitor_at(monitor);
        const GLFWvidmode *mode = screen ? glfwGetVideoMode(screen) : NULL;
        if (!mode)
            return false;
        if (!nc_is_window_fullscreen())
        {
            if (glfwGetPlatform() != GLFW_PLATFORM_WAYLAND)
                glfwGetWindowPos(nc.window, &nc.saved_x, &nc.saved_y);
            glfwGetWindowSize(nc.window, &nc.saved_width, &nc.saved_height);
        }
        glfwSetWindowMonitor(nc.window, screen, 0, 0, mode->width, mode->height, mode->refreshRate);
        return glfwGetWindowMonitor(nc.window) == screen;
    }
    if (nc_is_window_fullscreen())
        glfwSetWindowMonitor(nc.window, NULL, nc.saved_x, nc.saved_y,
                             nc.saved_width, nc.saved_height, GLFW_DONT_CARE);
    return !nc_is_window_fullscreen();
#else
    (void)enabled;
    (void)monitor;
    return false;
#endif
}

void nc_set_window_resizable(bool enabled)
{
#if !defined(__EMSCRIPTEN__) && !defined(NC_NATIVE)
    if (nc.ready)
        glfwSetWindowAttrib(nc.window, GLFW_RESIZABLE, enabled);
#else
    (void)enabled;
#endif
}

void nc_set_window_borderless(bool enabled)
{
#if !defined(__EMSCRIPTEN__) && !defined(NC_NATIVE)
    if (nc.ready)
        glfwSetWindowAttrib(nc.window, GLFW_DECORATED, !enabled);
#else
    (void)enabled;
#endif
}

void nc_set_window_icon(NcImage image)
{
#if !defined(__EMSCRIPTEN__) && !defined(NC_NATIVE)
    if (!nc.ready || glfwGetPlatform() == GLFW_PLATFORM_COCOA ||
        glfwGetPlatform() == GLFW_PLATFORM_WAYLAND)
        return;
    if (!image.pixels)
        glfwSetWindowIcon(nc.window, 0, NULL);
    else if (image.width > 0 && image.height > 0 && image.channels == 4)
    {
        GLFWimage icon = { image.width, image.height, (unsigned char *)image.pixels };
        glfwSetWindowIcon(nc.window, 1, &icon);
    }
#else
    (void)image;
#endif
}

bool nc_set_adaptive_vsync(void)
{
    if (!nc.ready)
        return false;
#if defined(NC_NATIVE) || defined(NC_GPU)
    nc_set_vsync(true);
    return false;
#else
    bool adaptive = glfwExtensionSupported("WGL_EXT_swap_control_tear") ||
                    glfwExtensionSupported("GLX_EXT_swap_control_tear");
    glfwSwapInterval(adaptive ? -1 : 1);
    nc.vsync = true;
    return adaptive;
#endif
}
