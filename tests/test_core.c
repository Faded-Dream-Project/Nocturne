/*
    test_core.c - window lifecycle, main loop, timing, input defaults.

    Runs headless (Xvfb). No real key presses happen, so it checks that
    input states start idle and that the loop/timing machinery is sound.
*/

#include "nocturne.h"

#include <stdio.h>

static int failures = 0;

static void check(bool ok, const char *what)
{
    printf("  %-4s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok)
        failures++;
}

int main(void)
{
    printf("== core ==\n");
    nc_set_log_level(NC_LOG_WARNING); // keep test output readable

    // Before a window exists: everything fails soft, loops terminate.
    check(nc_window_should_close(), "should_close is true before open");
    check(nc_get_window_width() == 0, "width is 0 before open");
    check(!nc_key_down(NC_KEY_A), "keys idle before open");
    check(nc_get_mouse_x() == 0.0f, "mouse x is 0 before open");
    check(nc_get_frame_time() == 0.0f, "frame time is 0 before open");

    check(!nc_set_window_fullscreen(true, 0) && !nc_is_window_fullscreen(), "no fullscreen before open");
    check(nc_get_monitor_count() == 0 && !nc_set_adaptive_vsync(), "no monitor before open");
    check(nc_get_letterbox_rect(320, 180, false).width == 0, "letterbox before open");

    // Window opens with the requested size.
    check(nc_open_window(320, 240, "nocturne tests"), "nc_open_window");
    check(nc_get_window_width() == 320, "width is 320");
    check(nc_get_window_height() == 240, "height is 240");
    check(!nc_window_should_close(), "should_close is false after open");

    check(nc_get_framebuffer_width() > 0 && nc_get_framebuffer_height() > 0, "framebuffer dimensions");
    NcVec2 scale = nc_get_window_scale();
    check(scale.x > 0 && scale.y > 0, "positive content scale");
    check(!nc_set_window_fullscreen(true, -1) && !nc_is_window_fullscreen(), "bad monitor ignored");
    check(nc_get_monitor_info(nc_get_monitor_count()).width == 0, "monitor upper bound");
    if (nc_get_monitor_count() > 0)
    {
        NcMonitorInfo primary = nc_get_monitor_info(0);
        check(primary.width > 0 && primary.height > 0, "primary monitor size");
    }
    NcRect box = nc_get_letterbox_rect(160, 90, false);
    check(box.x == 0 && box.y == 30 && box.width == 320 && box.height == 180, "letterbox 16:9");
    box = nc_get_letterbox_rect(120, 90, true);
    check(box.x == 40 && box.y == 30 && box.width == 240, "integer scale centers canvas");
    box = nc_get_letterbox_rect(640, 360, true);
    check(box.width == 320 && box.height == 180, "oversized canvas shrinks");
    NcVec2 center = nc_window_to_virtual(nc_vec2(160, 120), 120, 90, true);
    check(center.x == 60 && center.y == 45, "window center maps to virtual center");
    check(nc_window_to_virtual(nc_vec2(0, 0), 120, 90, true).x < 0, "bar maps outside canvas");
    check(nc_get_letterbox_rect(0, 90, false).width == 0, "invalid virtual size ignored");
    nc_set_window_size(-1, 0);
    check(nc_get_window_width() == 320, "invalid resize ignored");

    // Title and programmatic close flag.
    nc_set_window_title("renamed");
    nc_set_window_should_close(true);
    check(nc_window_should_close(), "set_window_should_close");
    nc_set_window_should_close(false);
    check(!nc_window_should_close(), "flag clears again");

    // Mouse starts inside the window.
    float mx = nc_get_mouse_x(), my = nc_get_mouse_y();
    check(mx >= 0.0f && mx <= 320.0f && my >= 0.0f && my <= 240.0f,
          "mouse starts inside the window");

    // Run frames: timing machinery. 120 frames at the 200 FPS target is more
    // than one 0.5 s FPS-measurement window.
    nc_set_target_fps(200);
    for (int i = 0; i < 120; i++)
    {
        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);
        nc_end_drawing();
    }
    // Software GL (Mesa llvmpipe in CI) renders 256x256 clears fast, but
    // the assertion must hold on the slowest CI runner: keep a floor that
    // still proves the counter ticks (a broken counter reads 0).
    check(nc_get_fps() > 25, "fps measured above 25");
    check(nc_get_frame_time() > 0.0f, "frame time positive");
    check(nc_get_frame_time() < 0.1f, "frame time sane");
    double t0 = nc_get_time();
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    nc_end_drawing();
    check(nc_get_time() >= t0, "time monotonic");

    // No real input: everything idle.
    bool any_key = false;
    for (int k = NC_KEY_NONE + 1; k < NC_KEY_COUNT; k++)
    {
        if (nc_key_down((NcKey)k))
            any_key = true;
    }
    check(!any_key, "no keys down without input");
    check(!nc_key_pressed(NC_KEY_ESCAPE), "nothing pressed");
    check(!nc_mouse_button_down(NC_MOUSE_BUTTON_LEFT), "no mouse buttons down");
    check(nc_get_mouse_wheel() == 0.0f, "wheel idle");
    check(nc_get_mouse_wheel_x() == 0.0f, "horizontal wheel idle");

    // Resize (X11 applies it asynchronously; give it a few frames).
    nc_set_window_size(300, 200);
    for (int i = 0; i < 5; i++)
    {
        nc_begin_drawing();
        nc_end_drawing();
    }
    check(nc_get_window_width() == 300, "resize to 300");
    check(nc_get_window_height() == 200, "resize to 200");

    // Clean teardown, then a second window in the same process.
    nc_close_window();
    check(nc_window_should_close() && nc_get_framebuffer_width() == 0, "closed state reset");
    check(nc_open_window_ex(320, 240, "nocturne tests 2", NC_FLAG_FIXED_SIZE), "reopen after close");
    nc_begin_drawing();
    nc_clear(NC_RED);
    nc_end_drawing();
    check(nc_get_fps() >= 0, "second window runs");
    nc_close_window();

    printf(failures == 0 ? "CORE TESTS PASSED\n" : "CORE TESTS FAILED (%d)\n", failures);
    return (failures == 0) ? 0 : 1;
}
