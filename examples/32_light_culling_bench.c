/*
    32_light_culling_bench.c - per-draw light culling cost measurement.

    5000 instanced cubes through nc_draw_scene, with 8, 32 or 64 enabled
    lights (one directional, the rest point lights scattered around the
    grid). The culling runs once per frame before the upload (the whole
    frame shares one selection). The readout prints the measured frame
    time as lights change: 1 switches 8 / 32 / 64, and the per-frame
    frame-time average appears next to it. Frame times come from
    nc_get_frame_time(). ESC quits.
*/

#include "nocturne.h"

#include <math.h>
#include <stdio.h>

#define CUBES 5000

int main(void)
{
    if (!nc_open_window(800, 520, "Nocturne: light culling bench"))
        return 1;
    nc_set_target_fps(0); // unthrottled: measure raw frame time

    NcMesh cube = nc_gen_mesh_cube();
    static NcMeshDraw draws[CUBES];
    for (int i = 0; i < CUBES; i++)
    {
        int x = i % 50, z = i / 50;
        draws[i].mesh = cube;
        draws[i].transform = nc_mat4_translate(-49.0f + x * 2.0f, 0.5f, -49.0f + z * 2.0f);
        draws[i].texture = (NcTexture){0};
        draws[i].tint = NC_WHITE;
    }

    NcCamera3D camera;
    camera.position = nc_vec3(0, 30, 85);
    camera.target = nc_vec3(0, 0, 0);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 45;
    camera.projection = NC_CAMERA_PERSPECTIVE;

    // Light presets: 1 sun + N lamps on a ring above the grid.
    int setting = 0;
    const int counts[3] = {8, 32, 64};
    for (int i = 1; i < NC_MAX_LIGHTS; i++)
        nc_set_light(i, (NcLight){0});

    float average = 0; // smoothed frame time in ms
    int frames = 0;
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        if (nc_key_pressed(NC_KEY_ONE))
            setting = 0;
        if (nc_key_pressed(NC_KEY_TWO))
            setting = 1;
        if (nc_key_pressed(NC_KEY_THREE))
            setting = 2;
        int want = counts[setting];
        int enabled = 0;
        for (int i = 0; i < NC_MAX_LIGHTS && enabled < want; i++)
        {
            NcLight l;
            if (i == 0)
                l = nc_make_directional_light(nc_vec3(-0.4f, -1, 0.2f), NC_WHITE);
            else
            {
                float a = (float)i / want * 6.2831853f;
                l = nc_make_point_light(nc_vec3(cosf(a) * 30.0f, 12.0f,
                                                 sinf(a) * 30.0f),
                                        NC_COLOR(255, 200, 150, 255), 45.0f);
            }
            nc_set_light(i, l);
            enabled++;
        }
        for (int i = enabled; i < NC_MAX_LIGHTS; i++)
            nc_set_light(i, (NcLight){0});

        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(40, 40, 55, 255));
        nc_draw_scene(draws, CUBES, 0);
        nc_end_mode3d();

        float ms = nc_get_frame_time() * 1000.0f;
        average += (ms - average) * 0.05f; // exponential smoothing
        frames++;
        char label[96];
        snprintf(label, sizeof label, "lights: %d   frame: %.2f ms (smoothed)",
                 want, average);
        nc_draw_text(20, 20, NC_WHITE, "%s", label);
        nc_draw_text(20, 44, NC_LIME, "1/2/3 = 8/32/64 lights; 5000 instanced cubes");
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    printf("settings: 8/32/64 lights over %d frames; smoothed ms at exit: %.2f\n",
           frames, average);
    nc_unload_mesh(cube);
    nc_close_window();
    return 0;
}
