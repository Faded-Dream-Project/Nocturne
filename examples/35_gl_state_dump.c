/*
    35_gl_state_dump.c - shadow-pass GL state diagnostic.

    Runs one pass of each type (directional, spot, point, cascaded) in
    sequence, then queries and prints the GL state the shadow path
    touches after every stage: framebuffer binding, draw buffer,
    viewport, depth mask, plus glGetError. At the very end it reads one
    pixel of the main framebuffer (window center) and prints its RGBA so
    a blank-frame bug shows up as "background color only". Designed for
    real-GPU diagnosis: run it, copy the console output back. Set
    NOCTURNE_DEBUG=1 in the environment for the engine's own per-stage
    GL state trail (log level DEBUG). ESC quits (or it self-exits after
    the diagnostic frames).
*/

#include "nocturne.h"

#include <stdio.h>
#include <stdlib.h>

// Query the state through the engine's debug API: nc_debug_gl_state()
// fills the struct from the current GL context (works on llvmpipe and
// real drivers alike; returns false when the GL driver lacks the
// queries, printing "unavailable" then).
static void report(const char *stage)
{
    NcGLState st;
    if (!nc_debug_gl_state(&st))
    {
        printf("%-28s GL state unavailable\n", stage);
        return;
    }
    printf("%-28s fbo=%u drawbuf=0x%x viewport=%dx%d depthmask=%d error=0x%x\n",
           stage, st.framebuffer, st.draw_buffer, st.viewport_w, st.viewport_h,
           st.depth_mask, st.gl_error);
}

int main(void)
{
    if (!getenv("NOCTURNE_KEEP"))
        nc_set_log_level(NC_LOG_DEBUG); // engine state trail on stdout
    if (!nc_open_window(400, 300, "Nocturne: GL state dump"))
        return 1;
    nc_set_target_fps(30);

    NcMesh sphere = nc_gen_mesh_sphere(16);
    NcCamera3D camera;
    camera.position = nc_vec3(0, 3, 8);
    camera.target = nc_vec3(0, 0, 0);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 45;
    camera.projection = NC_CAMERA_PERSPECTIVE;
    NcLight sun = nc_make_directional_light(nc_vec3(-0.5f, -1, -0.3f), NC_WHITE);
    NcLight spot = nc_make_spot_light(nc_vec3(0, 6, 0), nc_vec3(0.4f, -1, 0.2f),
                                       NC_WHITE, 0.6f, 12.0f);
    NcLight lamp = nc_make_point_light(nc_vec3(5, 3, 2), NC_WHITE, 10.0f);
    nc_set_light(0, sun);
    nc_set_light(1, spot);
    nc_set_light(2, lamp);

    printf("=== GL state dump (values after each stage) ===\n");
    int frames = 0;
    while (!nc_window_should_close() && frames < 3)
    {
        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);
        report("frame begin (window)");

        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(60, 60, 70, 255));
        report("begin_mode3d");

        // Directional
        bool d = nc_begin_shadow_pass(nc_vec3(-0.5f, -1, -0.3f), nc_vec3(0, 0, 0), 8.0f);
        if (d)
        {
            report("begin directional pass");
            nc_draw_mesh(sphere, nc_mat4_translate(0, 1, 0), (NcTexture){0}, NC_WHITE);
            nc_end_shadow_pass(0.9f);
            report("end directional pass");
        }

        // Spot
        bool s = nc_begin_spot_shadow_pass(spot.position, spot.direction,
                                           spot.angle, spot.range);
        if (s)
        {
            report("begin spot pass");
            nc_draw_mesh(sphere, nc_mat4_translate(0, 1, 0), (NcTexture){0}, NC_WHITE);
            nc_end_shadow_pass(0.85f);
            report("end spot pass");
        }

        // Point
        bool p = nc_begin_point_shadow_pass(lamp.position,
                                            nc_vec3(-0.6f, -0.5f, -0.6f), lamp.range);
        if (p)
        {
            report("begin point pass");
            nc_draw_mesh(sphere, nc_mat4_translate(0, 1, 0), (NcTexture){0}, NC_WHITE);
            nc_end_shadow_pass(0.5f);
            report("end point pass");
        }

        // Cascaded
        bool c = nc_begin_cascaded_shadow_pass(nc_vec3(-0.5f, -1, -0.3f),
                                               nc_vec3(0, 0, 0), 8.0f, &camera, 4);
        if (c)
        {
            report("begin cascaded pass");
            for (int k = 0; k < 4; k++)
            {
                nc_draw_mesh(sphere, nc_mat4_translate(0, 1, 0), (NcTexture){0}, NC_WHITE);
                if (!nc_next_shadow_cascade())
                    break;
            }
            report("cascades recorded");
            nc_end_shadow_pass(0.9f);
            report("end cascaded pass");
        }

        // The lit scene + HUD, as any game would draw them after the passes.
        nc_draw_mesh(sphere, nc_mat4_translate(0, 1, 0), (NcTexture){0}, NC_WHITE);
        nc_draw_grid(10, 1.0f);
        nc_end_mode3d();
        report("end_mode3d");
        nc_draw_text(8, 8, NC_LIME, "HUD TEXT (should be green on screen)");
        nc_end_drawing();
        report("frame end");

        // One pixel from the window center: background color only = a
        // blank frame; a lit pixel means the scene rendered.
        NcColor pixel = nc_read_screen_pixel(200, 150);
        printf("screen pixel (200,150): r=%d g=%d b=%d a=%d  %s\n",
               pixel.r, pixel.g, pixel.b, pixel.a,
               (pixel.r + pixel.g + pixel.b) > 90 ? "(non-background: scene visible)"
                                                 : "(background only)");
        frames++;
    }

    printf("=== expected: fbo matches begin/end pairs, viewport 400x300 after ends,\n");
    printf("=== drawbuf 0x405 (GL_BACK) or driver default, depthmask 1, error 0,\n");
    printf("=== and the center pixel non-background. Copy this output back.\n");

    nc_unload_mesh(sphere);
    nc_close_window();
    return 0;
}
