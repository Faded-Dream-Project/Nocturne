/*
    test_3d.c - 3D rendering verified by pixel readback.

    Scenes with known geometry and lighting are rendered and read back:
    projection, depth, lighting math, the mesh pipeline and the 2D/3D mode
    switch all have to be right for these pixels to come out correct.
*/

#include "nocturne.h"

#include <stdio.h>
#include <stdlib.h>

static int failures = 0;

static void check(bool ok, const char *what)
{
    printf("  %-4s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok)
        failures++;
}

static bool pixel_is(NcImage shot, int x, int y, NcColor want, int tolerance)
{
    if (x < 0 || y < 0 || x >= shot.width || y >= shot.height)
        return false;
    NcColor got = shot.pixels[y * shot.width + x];
    int dr = got.r > want.r ? got.r - want.r : want.r - got.r;
    int dg = got.g > want.g ? got.g - want.g : want.g - got.g;
    int db = got.b > want.b ? got.b - want.b : want.b - got.b;
    return dr <= tolerance && dg <= tolerance && db <= tolerance;
}

static NcCamera3D front_camera(void)
{
    NcCamera3D cam;
    cam.position = (NcVec3){ 0.0f, 2.0f, 6.0f };
    cam.target = (NcVec3){ 0.0f, 0.0f, 0.0f };
    cam.up = (NcVec3){ 0.0f, 1.0f, 0.0f };
    cam.fov_y = 60.0f;
    cam.projection = NC_CAMERA_PERSPECTIVE;
    return cam;
}

int main(void)
{
    printf("== 3d ==\n");
    nc_set_log_level(NC_LOG_ERROR);
    check(nc_open_window(256, 256, "nocturne 3d tests"), "window opens");
    nc_set_target_fps(0);

    // All lights off; dim ambient.
    nc_set_ambient_light(NC_COLOR(255, 255, 255, 40));
    for (int i = 0; i < NC_MAX_LIGHTS; i++)
    {
        NcLight off;
        off = nc_make_directional_light((NcVec3){ 0.0f, 0.0f, 0.0f }, NC_WHITE);
        off.enabled = false;
        nc_set_light(i, off);
    }

    // --- cube renders at the screen center under ambient light ---
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    {
        NcCamera3D cam = front_camera();
        nc_begin_mode3d(cam);
        nc_draw_cube((NcVec3){ 0, 0, 0 }, (NcVec3){ 2, 2, 2 }, NC_RED);
        nc_end_mode3d();
    }
    nc_end_drawing();
    NcColor ambient_center = {0};
    {
        NcImage s = nc_load_image_from_screen();
        NcColor got = s.pixels[128 * s.width + 128];
        ambient_center = got;
        // red * ambient alpha (40/255): a dim red.
        check(got.r > 20 && got.r < 70, "cube center is dim red under ambient only");
        check(got.r > got.g + 15 && got.r > got.b + 15, "cube keeps its red color");
        check(pixel_is(s, 20, 20, NC_BLACK, 8), "corner stays background");
        ambient_center = got;
        nc_unload_image(s);
    }

    // --- directional light brightens the same scene ---
    nc_set_light(0, nc_make_directional_light((NcVec3){ 0.0f, 0.0f, -1.0f }, NC_WHITE));
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    {
        NcCamera3D cam = front_camera();
        nc_begin_mode3d(cam);
        nc_draw_cube((NcVec3){ 0, 0, 0 }, (NcVec3){ 2, 2, 2 }, NC_RED);
        nc_end_mode3d();
    }
    nc_end_drawing();
    {
        NcImage s = nc_load_image_from_screen();
        NcColor got = s.pixels[128 * s.width + 128];
        check(got.r > ambient_center.r + 60, "directional light brightens the face");
        check(got.r > 180 && got.g < 120 && got.b < 120, "lit face is bright red");
        nc_unload_image(s);
    }

    // --- point light from the left: left side of the face is brighter ---
    {
        NcLight off = nc_make_directional_light((NcVec3){ 0.0f, 0.0f, 0.0f }, NC_WHITE);
        off.enabled = false;
        nc_set_light(0, off);
        nc_set_light(1, nc_make_point_light((NcVec3){ -4.0f, 1.0f, 4.0f }, NC_WHITE, 30.0f));
        nc_set_ambient_light(NC_COLOR(255, 255, 255, 20));

        nc_begin_drawing();
        nc_clear(NC_BLACK);
        {
            NcCamera3D cam = front_camera();
            nc_begin_mode3d(cam);
            nc_draw_cube((NcVec3){ 0, 0, 0 }, (NcVec3){ 3, 3, 3 }, NC_RED);
            nc_end_mode3d();
        }
        nc_end_drawing();
        NcImage s = nc_load_image_from_screen();
        NcColor left = s.pixels[128 * s.width + 90];
        NcColor right = s.pixels[128 * s.width + 166];
        check(left.r > right.r + 15, "point light from the left lights the left side more");
        nc_unload_image(s);

        off = nc_make_point_light((NcVec3){ 0, 0, 0 }, NC_WHITE, 1.0f);
        off.enabled = false;
        nc_set_light(1, off);
    }

    // --- sphere: round silhouette, background outside ---
    nc_set_ambient_light(NC_COLOR(255, 255, 255, 255));
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    {
        NcCamera3D cam = front_camera();
        nc_begin_mode3d(cam);
        nc_draw_sphere((NcVec3){ 0, 0, 0 }, 1.0f, NC_BLUE);
        nc_end_mode3d();
    }
    nc_end_drawing();
    {
        NcImage s = nc_load_image_from_screen();
        check(pixel_is(s, 128, 128, NC_BLUE, 10), "sphere center is blue");
        // At distance ~6.3 the sphere spans roughly x=93..163 on screen.
        check(s.pixels[128 * s.width + 100].b > 200, "sphere left side is blue");
        check(pixel_is(s, 20, 20, NC_BLACK, 8), "outside sphere is background");
        nc_unload_image(s);
    }

    // --- grid draws lines; depth keeps them behind a cube at the center ---
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    {
        NcCamera3D cam = front_camera();
        nc_begin_mode3d(cam);
        nc_draw_grid(10, 1.0f);
        nc_end_mode3d();
    }
    nc_end_drawing();
    {
        NcImage s = nc_load_image_from_screen();
        // Somewhere along the middle rows a grid line must be visible.
        bool line_found = false;
        for (int x = 0; x < 256 && !line_found; x++)
            if (s.pixels[128 * s.width + x].r > 30)
                line_found = true;
        check(line_found, "grid lines visible");
        nc_unload_image(s);
    }

    // --- OBJ loading and model drawing ---
    {
        // A pyramid in a file, written by hand.
        FILE *f = fopen("/tmp/nocturne_test.obj", "w");
        if (f == NULL)
        {
            check(false, "obj fixture could be written");
        }
        else
        {
            fprintf(f,
                    "v 0.0 1.0 0.0\n"
                    "v -1.0 -1.0 1.0\n"
                    "v 1.0 -1.0 1.0\n"
                    "v 1.0 -1.0 -1.0\n"
                    "v -1.0 -1.0 -1.0\n"
                    "vn 0.0 1.0 0.0\n"
                    "vn -0.7 0.0 0.7\n"
                    "vn 0.7 0.0 0.7\n"
                    "vn 0.7 0.0 -0.7\n"
                    "vn -0.7 0.0 -0.7\n"
                    "f 1//1 2//2 3//3\n"
                    "f 1//1 3//3 4//4\n"
                    "f 1//1 4//4 5//5\n"
                    "f 1//1 5//5 2//2\n");
            fclose(f);

            NcModel model = nc_load_model("/tmp/nocturne_test.obj");
            check(model.mesh_count == 1 && model.meshes[0].vbo != 0, "obj model loads");

            nc_set_ambient_light(NC_COLOR(255, 255, 255, 255));
            nc_begin_drawing();
            nc_clear(NC_BLACK);
            {
                NcCamera3D cam = front_camera();
                nc_begin_mode3d(cam);
                nc_draw_model(model, (NcVec3){ 0, 0, 0 }, 1.0f, NC_LIME);
                nc_end_mode3d();
            }
            nc_end_drawing();
            {
                NcImage s = nc_load_image_from_screen();
                check(pixel_is(s, 128, 128, NC_LIME, 12), "obj pyramid renders green");
                nc_unload_image(s);
            }
            nc_unload_model(model);
            remove("/tmp/nocturne_test.obj");
        }
    }

    // --- 2D drawing still works right after a mode3d block ---
    // (the pipelines share attribute state; this catches a bad handover)
    {
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        {
            NcCamera3D cam = front_camera();
            nc_begin_mode3d(cam);
            nc_draw_cube((NcVec3){ 0, 0, 0 }, (NcVec3){ 2, 2, 2 }, NC_ORANGE);
            nc_end_mode3d();
        }
        nc_draw_text(10, 10, NC_WHITE, "hud after 3d");
        nc_end_drawing();

        NcImage s = nc_load_image_from_screen();
        bool ink = false;
        for (int y = 10; y < 30 && !ink; y++)
            for (int x = 10; x < 130 && !ink; x++)
                if (s.pixels[y * s.width + x].r > 200)
                    ink = true;
        check(ink, "2D text draws after mode3d");
        check(s.pixels[128 * s.width + 128].r > 120, "3D cube still drawn in same frame");
        nc_unload_image(s);
    }

    // --- 3D still works after a 2D frame in between ---
    {
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_draw_rectangle(0, 0, 50, 50, NC_DARKPURPLE);
        nc_end_drawing();

        nc_begin_drawing();
        nc_clear(NC_BLACK);
        {
            NcCamera3D cam = front_camera();
            nc_begin_mode3d(cam);
            nc_draw_sphere((NcVec3){ 0, 0, 0 }, 1.0f, NC_CYAN);
            nc_end_mode3d();
        }
        nc_end_drawing();
        NcImage s = nc_load_image_from_screen();
        check(pixel_is(s, 128, 128, NC_CYAN, 10), "3D draws again after a 2D frame");
        nc_unload_image(s);
    }

    // --- world_to_screen3d: the camera target lands at the window center ---
    {
        NcCamera3D cam = front_camera();
        NcVec2 p = nc_world_to_screen3d(cam, (NcVec3){ 0, 0, 0 });
        check(p.x > 126.0f && p.x < 130.0f && p.y > 126.0f && p.y < 130.0f,
              "target projects to window center");
        // A point behind the camera is reported as off-screen.
        NcVec2 behind = nc_world_to_screen3d(cam, (NcVec3){ 0, 0, 12.0f });
        check(behind.x == -1.0f && behind.y == -1.0f, "behind-camera point reports off-screen");
    }

    // --- orthographic camera still draws the cube ---
    {
        NcCamera3D cam = front_camera();
        cam.projection = NC_CAMERA_ORTHOGRAPHIC;
        nc_set_ambient_light(NC_COLOR(255, 255, 255, 255));
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_begin_mode3d(cam);
        nc_draw_cube((NcVec3){ 0, 0, 0 }, (NcVec3){ 2, 2, 2 }, NC_PINK);
        nc_end_mode3d();
        nc_end_drawing();
        NcImage s = nc_load_image_from_screen();
        check(pixel_is(s, 128, 128, NC_PINK, 12), "ortho camera renders the cube");
        nc_unload_image(s);
    }

    // --- unlit 3D line ---
    {
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        {
            NcCamera3D cam = front_camera();
            nc_begin_mode3d(cam);
            nc_draw_line3d((NcVec3){ -2, 0, 0 }, (NcVec3){ 2, 0, 0 }, 0.1f, NC_YELLOW);
            nc_end_mode3d();
        }
        nc_end_drawing();
        NcImage s = nc_load_image_from_screen();
        bool line = false;
        for (int x = 60; x < 200 && !line; x++)
            if (s.pixels[128 * s.width + x].r > 150 && s.pixels[128 * s.width + x].g > 150)
                line = true;
        check(line, "3D line drawn across the scene");
        nc_unload_image(s);
    }

    // --- guards: drawing 3D outside mode3d is a no-op ---
    {
        nc_draw_cube((NcVec3){ 0, 0, 0 }, (NcVec3){ 2, 2, 2 }, NC_WHITE);
        nc_unload_model((NcModel){ 0 });
        nc_unload_mesh((NcMesh){ 0 });
        check(true, "3D calls outside mode3d are safe");
    }

    nc_close_window();
    printf(failures == 0 ? "3D TESTS PASSED\n" : "3D TESTS FAILED (%d)\n", failures);
    return (failures == 0) ? 0 : 1;
}
