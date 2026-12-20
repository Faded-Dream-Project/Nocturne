/*
    29_spot_shadow.c - spot and point light shadows.

    A spotlight above the origin casts a rotating shadow; a point light
    casts a one-face shadow from the side. S toggles the spot cone, P the
    point face, and the readout shows which passes recorded. The grid and
    the sphere receive both maps. ESC quits.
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

    NcLight spot = nc_make_spot_light(nc_vec3(0, 6, 0), nc_vec3(0.4f, -1, 0.2f),
                                      NC_COLOR(255, 245, 220, 255), 0.5f, 12.0f);
    nc_set_light(0, spot);
    NcLight lamp = nc_make_point_light(nc_vec3(6, 3, 2), NC_COLOR(90, 140, 255, 255), 10.0f);
    nc_set_light(1, lamp);

    bool checked = false;
    NcCamera3D camera;
    camera.position = nc_vec3(7, 4.5f, 8.0f);
    camera.target = nc_vec3(0, 0.5f, 0);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 45;
    camera.projection = NC_CAMERA_PERSPECTIVE;

    float spin = 0;
    bool spot_on = true, point_on = true;
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        if (nc_key_pressed(NC_KEY_S))
            spot_on = !spot_on;
        if (nc_key_pressed(NC_KEY_P))
            point_on = !point_on;
        spin += 0.005f;
        spot.direction = nc_vec3(0.8f * cosf(spin), -1.0f, 0.4f * sinf(spin));
        nc_set_light(0, spot);

        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(25, 25, 35, 255));
        // Record the spot cone's depth, then the point light's face. Both
        // passes run inside the 3D block like the directional one.
        bool spot_pass = spot_on && nc_begin_spot_shadow_pass(spot.position, spot.direction,
                                                              spot.angle, spot.range);
        if (spot_pass)
        {
            nc_draw_mesh(sphere, nc_mat4_translate(0, 0.5f, 0), (NcTexture){0}, NC_WHITE);
            nc_end_shadow_pass(0.85f);
        }
        bool point_pass = point_on && nc_begin_point_shadow_pass(lamp.position,
                                                                nc_vec3(-0.6f, -0.3f, -0.7f), lamp.range);
        if (point_pass)
        {
            nc_draw_mesh(column, nc_mat4_translate(2.5f, 1.0f, -1.5f), (NcTexture){0}, NC_WHITE);
            nc_end_shadow_pass(0.5f);
        }
        nc_set_ambient_light(NC_COLOR(25, 25, 35, 255));
        nc_draw_plane((NcVec3){ 0, 0, 0 }, (NcVec2){ 24, 24 }, NC_COLOR(120, 120, 126, 255));
        nc_draw_grid(10, 1.0f);
        nc_draw_mesh(sphere, nc_mat4_translate(0, 0.5f, 0), (NcTexture){0}, NC_WHITE);
        nc_draw_mesh(column, nc_mat4_translate(2.5f, 1.0f, -1.5f), (NcTexture){0}, NC_WHITE);
        nc_draw_cylinder(nc_vec3(2.5f, 1.0f, -1.5f), 0.5f, 2.0f, NC_WHITE);
        nc_end_mode3d();

        nc_draw_text(20, 20, NC_WHITE, "spot cone: %s   point face: %s",
                     spot_on ? "on" : "off", point_on ? "on" : "off");
        nc_draw_text(20, 44, NC_LIME, "S spot, P point, ESC quits");
        nc_end_drawing();

        // One-shot assertion: the ground beyond the sphere, opposite the
        // spot's direction, lies inside the cone's shadow; a lit patch
        // further out does not. The spot looks toward (0.4,-1,0.2) from
        // (0,6,0), so the shadow of the origin sphere lands around the
        // screen center-left, and the far right floor stays lit.
        if (!checked && spot_pass)
        { // only when the spot pass actually recorded (native declines it)
            checked = true;
            NcImage s = nc_load_image_from_screen();
            NcColor *px = (NcColor *)s.pixels;
            int shadow_y = (int)(s.height * 0.62f);
            NcColor dark = px[shadow_y * s.width + s.width / 2 - (int)(s.width * 0.06f)];
            NcColor lite = px[shadow_y * s.width + s.width - (int)(s.width * 0.08f)];
            bool pass = (dark.r + dark.g + dark.b) < (lite.r + lite.g + lite.b) - 18;
            printf("EX29 shadow=(%d,%d,%d) lit=(%d,%d,%d) %s\n",
                   dark.r, dark.g, dark.b, lite.r, lite.g, lite.b,
                   pass ? "PASS" : "FAIL");
            nc_unload_image(s);
        }

        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    nc_unload_mesh(sphere);
    nc_unload_mesh(column);
    nc_close_window();
    return 0;
}
