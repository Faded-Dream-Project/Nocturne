/*
    07_camera2d.c - a 2D camera following a bouncing ball.

    The world is drawn through nc_begin_mode2d/end_mode2d: world coordinates,
    camera transform applied. Scroll to zoom, hold R to rotate, click to
    nudge the camera target with the mouse (screen -> world conversion).
*/

#include "nocturne.h"

#include <math.h>

int main(void)
{
    nc_open_window(800, 450, "Nocturne: camera2d");
    nc_set_target_fps(60);

    NcCamera2D cam;
    cam.target = (NcVec2){ 400.0f, 225.0f };
    cam.offset = (NcVec2){ 400.0f, 225.0f }; // target appears at window center
    cam.rotation = 0.0f;
    cam.zoom = 1.0f;

    // Ball physics state.
    NcVec2 ball = { 400.0f, 100.0f };
    NcVec2 speed = { 160.0f, 0.0f };

    while (!nc_window_should_close())
    {
        float dt = nc_get_frame_time();

        // Bounce inside a world-sized box.
        ball.x += speed.x * dt;
        ball.y += speed.y * dt;
        if (ball.x < 40.0f || ball.x > 760.0f)
            speed.x = -speed.x;
        if (ball.y < 40.0f || ball.y > 410.0f)
            speed.y = -speed.y;
        else
            speed.y += 500.0f * dt; // gravity

        // Smoothly move the camera toward the ball.
        cam.target.x += (ball.x - cam.target.x) * nc_clamp(dt * 4.0f, 0.0f, 1.0f);
        cam.target.y += (ball.y - cam.target.y) * nc_clamp(dt * 4.0f, 0.0f, 1.0f);

        cam.zoom += nc_get_mouse_wheel() * 0.1f;
        if (cam.zoom < 0.25f)
            cam.zoom = 0.25f;
        if (cam.zoom > 4.0f)
            cam.zoom = 4.0f;

        if (nc_key_down(NC_KEY_R))
            cam.rotation += 20.0f * dt;
        else if (cam.rotation != 0.0f)
        {
            // Spring back to level.
            cam.rotation *= 1.0f - nc_clamp(dt * 5.0f, 0.0f, 1.0f);
            if (fabsf(cam.rotation) < 0.1f)
                cam.rotation = 0.0f;
        }

        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);

        // ---- world layer ----
        nc_begin_mode2d(cam);

        // A grid so the camera motion is visible.
        for (int x = 0; x <= 800; x += 50)
            nc_draw_line((float)x, 0.0f, (float)x, 450.0f, 1.0f, nc_fade(NC_WHITE, 0.08f));
        for (int y = 0; y <= 450; y += 50)
            nc_draw_line(0.0f, (float)y, 800.0f, (float)y, 1.0f, nc_fade(NC_WHITE, 0.08f));

        // World frame.
        nc_draw_rectangle_lines(0, 0, 800, 450, 3.0f, NC_DARKPURPLE);

        // The ball and its shadow.
        nc_draw_circle(ball.x, ball.y + 14.0f, 16.0f, nc_fade(NC_BLACK, 0.35f));
        nc_draw_circle(ball.x, ball.y, 16.0f, NC_LIME);
        nc_draw_circle(ball.x - 5.0f, ball.y - 5.0f, 6.0f, nc_fade(NC_WHITE, 0.8f));

        // Click anywhere: draw a marker at the world point under the cursor.
        if (nc_mouse_button_down(NC_MOUSE_BUTTON_LEFT))
        {
            NcVec2 w = nc_screen_to_world2d(cam, nc_get_mouse_position());
            nc_draw_circle(w.x, w.y, 8.0f, NC_ORANGE);
        }

        nc_end_mode2d();

        // ---- screen layer (fixed) ----
        nc_draw_text(10, 5, NC_WHITE,
                     "camera2d: wheel = zoom (%.2f), R = rotate, drag = world marker",
                     cam.zoom);
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_close_window();
    return 0;
}
