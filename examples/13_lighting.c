/*
    13_lighting.c - ambient + point lights + Blinn-Phong shading.

    Three colored point lights orbit a field of spheres on a plane.
    Keys 1/2/3 toggle the lights; A/Z adjust the ambient level.
*/

#include "nocturne.h"

#include <math.h>

int main(void)
{
    nc_open_window(800, 450, "Nocturne: lighting");
    nc_set_target_fps(60);

    NcCamera3D cam;
    cam.position = (NcVec3){ 0.0f, 7.0f, 13.0f };
    cam.target = (NcVec3){ 0.0f, 1.0f, 0.0f };
    cam.up = (NcVec3){ 0.0f, 1.0f, 0.0f };
    cam.fov_y = 50.0f;
    cam.projection = NC_CAMERA_PERSPECTIVE;

    bool light_on[3] = { true, true, true };
    int ambient = 30;

    while (!nc_window_should_close())
    {
        float t = (float)nc_get_time();

        if (nc_key_pressed(NC_KEY_ONE))
            light_on[0] = !light_on[0];
        if (nc_key_pressed(NC_KEY_TWO))
            light_on[1] = !light_on[1];
        if (nc_key_pressed(NC_KEY_THREE))
            light_on[2] = !light_on[2];
        if (nc_key_down(NC_KEY_A))
            ambient = (ambient < 250) ? ambient + 2 : 255;
        if (nc_key_down(NC_KEY_Z))
            ambient = (ambient > 4) ? ambient - 2 : 0;

        nc_set_ambient_light(NC_COLOR(255, 255, 255, ambient));

        // Three orbiting lights.
        const NcColor colors[3] = { NC_RED, NC_LIME, NC_BLUE };
        const float phases[3] = { 0.0f, 2.1f, 4.2f };
        NcVec3 positions[3];
        for (int i = 0; i < 3; i++)
        {
            positions[i].x = cosf(t * 0.7f + phases[i]) * 5.0f;
            positions[i].y = 2.5f + sinf(t * 1.3f + phases[i]) * 1.5f;
            positions[i].z = sinf(t * 0.7f + phases[i]) * 5.0f;

            NcLight l = nc_make_point_light(positions[i], colors[i], 9.0f);
            l.enabled = light_on[i];
            nc_set_light(i, l);
        }

        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);

        nc_begin_mode3d(cam);

        // Ground and a 4x3 field of white spheres.
        nc_draw_plane((NcVec3){ 0.0f, 0.0f, 0.0f }, (NcVec2){ 20.0f, 20.0f },
                      NC_COLOR(60, 60, 75, 255));
        for (int x = 0; x < 4; x++)
        {
            for (int z = 0; z < 3; z++)
            {
                float px = (float)(x - 1) * 3.0f;
                float pz = (float)(z - 1) * 3.0f;
                nc_draw_sphere((NcVec3){ px, 0.8f, pz }, 0.8f, NC_WHITE);
            }
        }

        // Light markers (unlit glowing balls where the lights are).
        for (int i = 0; i < 3; i++)
        {
            if (light_on[i])
            {
                nc_draw_sphere(positions[i], 0.15f, colors[i]);
            }
        }

        nc_end_mode3d();

        nc_draw_text(10, 5, NC_WHITE, "lighting: 1/2/3 = toggle lights, A/Z = ambient - %d fps",
                     nc_get_fps());
        nc_draw_text(10, 25, NC_WHITE, "ambient %d/255", ambient);
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_close_window();
    return 0;
}
