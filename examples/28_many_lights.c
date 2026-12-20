/*
    28_many_lights.c - more than eight lights with culling.

    64 light slots exist; the shader shades the 8 most relevant per draw:
    every enabled directional light first, then point lights scored by
    contribution. Nine point lights ring the center; WASD orbits the
    camera and shows the culling trade off lights as you move. The readout
    shows nc_light_count(). ESC quits.
*/

#include "nocturne.h"

#include <stdio.h>

int main(void)
{
    if (!nc_open_window(800, 520, "Nocturne: many lights"))
        return 1;
    nc_set_target_fps(60);

    // Nine point lights in a ring plus the sun: ten lights, eight shade.
    NcLight sun = nc_make_directional_light(nc_vec3(0.3f, -1, 0.2f),
                                            NC_COLOR(120, 120, 140, 255));
    nc_set_light(0, sun);
    NcColor hues[9] = {
        NC_COLOR(255, 80, 80, 255),   NC_COLOR(255, 160, 60, 255),
        NC_COLOR(255, 240, 60, 255),  NC_COLOR(120, 255, 60, 255),
        NC_COLOR(60, 255, 200, 255),  NC_COLOR(60, 200, 255, 255),
        NC_COLOR(120, 120, 255, 255), NC_COLOR(255, 60, 200, 255),
        NC_COLOR(255, 60, 120, 255),
    };
    for (int i = 0; i < 9; i++)
    {
        float a = (float)i / 9.0f * 6.2831853f;
        NcLight lamp = nc_make_point_light(nc_vec3(__builtin_cosf(a) * 3.0f, 1.2f,
                                                   __builtin_sinf(a) * 3.0f),
                                           hues[i], 5.0f);
        nc_set_light(1 + i, lamp);
    }

    NcMesh sphere = nc_gen_mesh_sphere(24);
    NcCamera3D camera;
    camera.position = nc_vec3(0, 2.0f, 6.0f);
    camera.target = nc_vec3(0, 0.5f, 0);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 45;
    camera.projection = NC_CAMERA_PERSPECTIVE;

    float angle = 0;
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        if (nc_key_down(NC_KEY_A))
            angle -= 0.02f;
        if (nc_key_down(NC_KEY_D))
            angle += 0.02f;
        camera.position.x = __builtin_sinf(angle) * 6.0f;
        camera.position.z = __builtin_cosf(angle) * 6.0f;

        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(20, 20, 30, 255));
        nc_draw_mesh(sphere, nc_mat4_translate(0, 0.5f, 0), (NcTexture){0}, NC_WHITE);
        nc_draw_grid(10, 1.0f);
        nc_end_mode3d();

        char text[96];
        snprintf(text, sizeof text, "enabled lights: %d of %d slots (8 shaded)",
                 nc_light_count(), NC_MAX_LIGHTS);
        nc_draw_text(20, 20, NC_WHITE, "%s", text);
        nc_draw_text(20, 44, NC_LIME, "A/D orbit; the ring trades off lights by score");
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    nc_unload_mesh(sphere);
    nc_close_window();
    return 0;
}
