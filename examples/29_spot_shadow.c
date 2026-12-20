/*
    29_spot_shadow.c - spot and point light shadows.

    One depth map is active at a time. S selects the spot cone, P the
    point face. Compare both against a fixed, unshadowed frame at startup.
*/

#include "nocturne.h"

#include <math.h>
#include <stdio.h>

int main(void)
{
    if (!nc_open_window(800, 520, "Nocturne: spot shadows"))
        return 1;
    nc_set_target_fps(60);

    NcMesh sphere = nc_gen_mesh_sphere(24);
    NcMesh column = nc_gen_mesh_cylinder(16);

    NcLight spot = nc_make_spot_light(nc_vec3(-3, 6, 0), nc_vec3(0.4f, -1, 0.2f),
                                      NC_COLOR(255, 245, 220, 255), 0.5f, 12.0f);
    nc_set_light(0, spot);
    NcLight lamp = nc_make_point_light(nc_vec3(6, 3, 2), NC_COLOR(120, 175, 255, 255), 22.0f);
    nc_set_light(1, lamp);

    // Use the same silhouette in the depth map and the color pass.
    NcMat4 pillar = nc_mat4_multiply(nc_mat4_translate(2.5f, 1.0f, -1.5f),
                                     nc_mat4_scale(.8f, 2, .8f));
    NcImage reference = {0};
    bool failed = false;
    NcCamera3D camera;
    camera.position = nc_vec3(7, 4.5f, 8.0f);
    camera.target = nc_vec3(0, 0.5f, 0);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 45;
    camera.projection = NC_CAMERA_PERSPECTIVE;

    float spin = 0;
    bool use_spot = true;
    int frame = 0;
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        if (frame < 6)
            frame++;
        if (nc_key_pressed(NC_KEY_S))
            use_spot = true;
        if (nc_key_pressed(NC_KEY_P))
            use_spot = false;
        if (frame > 5)
            spin += 0.005f;
        spot.direction = nc_vec3(0.6f + 0.1f * cosf(spin), -1.0f, 0.15f * sinf(spin));
        nc_set_light(0, spot);

        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(25, 25, 35, 255));
        bool spot_on = frame == 4 || (frame > 5 && use_spot);
        bool point_on = frame == 5 || (frame > 5 && !use_spot);
        bool spot_pass = spot_on && nc_begin_spot_shadow_pass(spot.position, spot.direction,
                                                              spot.angle, spot.range);
        if (spot_pass)
        {
            nc_draw_mesh(sphere, nc_mat4_translate(0, 1.5f, 0), (NcTexture){0}, NC_WHITE);
            nc_end_shadow_pass(0.85f);
        }
        bool point_pass = point_on && nc_begin_point_shadow_pass(lamp.position,
                                                                nc_vec3(-0.6f, -0.3f, -0.7f), lamp.range);
        if (point_pass)
        {
            nc_draw_mesh(column, pillar, (NcTexture){0}, NC_WHITE);
            nc_end_shadow_pass(0.85f);
        }
        nc_set_ambient_light(NC_COLOR(25, 25, 35, 255));
        nc_draw_plane((NcVec3){ 0, 0, 0 }, (NcVec2){ 24, 24 }, NC_COLOR(120, 120, 126, 255));
        nc_draw_grid(10, 1.0f);
        nc_draw_mesh(sphere, nc_mat4_translate(0, 1.5f, 0), (NcTexture){0}, NC_WHITE);
        nc_draw_mesh(column, pillar, (NcTexture){0}, NC_WHITE);
        nc_end_mode3d();

        nc_draw_text(20, 20, NC_WHITE, "spot cone: %s   point face: %s",
                     spot_pass ? "on" : "off", point_pass ? "on" : "off");
        nc_draw_text(20, 44, NC_LIME, "S spot, P point, ESC quits");
        nc_end_drawing();

        // Freeze the lights and compare the same pixels with and without
        // each map. Ignore the HUD and require a localized, visible change.
        if (frame == 3)
            reference = nc_load_image_from_screen();
        if (frame == 4 || frame == 5)
        {
            const char *name = frame == 4 ? "spot" : "point";
            if (spot_pass || point_pass)
            {
                NcImage shot = nc_load_image_from_screen();
                int darker = 0;
                if (reference.pixels && shot.pixels && reference.width == shot.width &&
                    reference.height == shot.height)
                {
                    for (int i = shot.width * (shot.height / 5); i < shot.width * shot.height; i++)
                    {
                        NcColor a = reference.pixels[i], b = shot.pixels[i];
                        if (a.r + a.g + a.b > b.r + b.g + b.b + 18)
                            darker++;
                    }
                }
                bool pass = darker > 50 && darker < shot.width * shot.height / 4;
                printf("EX29 %s: %d darker pixels %s\n", name, darker, pass ? "PASS" : "FAIL");
                failed |= !pass;
                nc_unload_image(shot);
            }
            else
                printf("EX29 %s pass unavailable\n", name);
        }
        if (frame == 5)
        {
            nc_unload_image(reference);
            reference = (NcImage){0};
        }

        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    nc_unload_image(reference);
    nc_unload_mesh(sphere);
    nc_unload_mesh(column);
    nc_close_window();
    return failed ? 1 : 0;
}
