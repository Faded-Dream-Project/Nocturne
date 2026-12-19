/* State shared by fullscreen native hosts. Only the game thread writes it. */
#include "nc_internal.h"
#include <time.h>

static struct {
    bool keys[NC_KEY_COUNT];
    bool pressed, tap, paused;
    NcVec2 pointer;
    double start;
} host;

double nc__native_time(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    double now = ts.tv_sec + ts.tv_nsec * 1e-9;
    if (!host.start)
        host.start = now;
    return now - host.start;
}

void nc__native_resize(int width, int height, int pixels_w, int pixels_h)
{
    if (width > 0 && height > 0 && pixels_w > 0 && pixels_h > 0)
    {
        nc.window_width = width;
        nc.window_height = height;
        nc.fb_width = pixels_w;
        nc.fb_height = pixels_h;
    }
}

void nc__native_pointer(float x, float y, bool down)
{
    host.pointer = nc_vec2(x, y);
    if (down && !host.pressed)
        host.tap = true;
    host.pressed = down;
}

void nc__native_touch(int64_t id, float x, float y, bool down)
{
    int i = 0;
    while (i < nc.touch_count && nc.touches[i].id != id)
        i++;
    if (down)
    {
        if (i == NC_MAX_TOUCHES)
            return;
        if (i == nc.touch_count)
            nc.touch_count++;
        nc.touches[i] = (NcTouch){ id, {x, y} };
    }
    else if (i < nc.touch_count)
    {
        nc.touch_count--;
        memmove(nc.touches + i, nc.touches + i + 1, (size_t)(nc.touch_count-i)*sizeof(NcTouch));
    }
    if (nc.touch_count)
        nc__native_pointer(nc.touches[0].position.x, nc.touches[0].position.y, true);
    else
        nc__native_pointer(x, y, false);
}

void nc__native_cancel_touches(void)
{
    nc.touch_count = 0;
    host.tap = host.pressed = false;
}

void nc__native_key(NcKey key, bool pressed)
{
    if (key > NC_KEY_NONE && key < NC_KEY_COUNT)
        host.keys[key] = pressed;
}

void nc__native_input(void)
{
    memcpy(nc.keys_current, host.keys, sizeof(host.keys));
    nc.mouse_x = host.pointer.x;
    nc.mouse_y = host.pointer.y;
    nc.mouse_current[NC_MOUSE_BUTTON_LEFT] = host.pressed || host.tap;
    host.tap = false;
}

void nc__native_pause(bool paused)
{
    if (host.paused == paused)
        return;
    host.paused = paused;
    if (paused)
    {
        memset(host.keys, 0, sizeof(host.keys));
        nc__native_cancel_touches();
    }
    else
    {
        nc.time_prev_frame = nc.fps_time_start = nc__native_time();
        nc.fps_counter = 0;
        nc.frame_time = 0;
    }
    nc__native_audio(paused);
    if (nc.lifecycle)
        nc.lifecycle(paused, nc.lifecycle_user);
}

void nc__native_reset(void)
{
    memset(&host, 0, sizeof(host));
}
