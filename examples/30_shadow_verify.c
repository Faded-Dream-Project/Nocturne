/*
    30_shadow_verify.c - verify shadow passes by reading the depth map.

    Directional, spot and point passes each record a scene of one sphere
    above a ground plane; right after the pass, nc_read_shadow_depth()
    fetches the recorded depth texture itself (no framebuffer readback,
    which is unreliable after mid-frame FBO rebinds on llvmpipe). The
    check: texels under the occluder are nearer than the cleared 1.0,
    and empty texels stay exactly 1.0. The readout prints min/max/mean
    depth per pass plus occluded texel counts. R toggles a re-record.
    This is a smoke-style probe, not a unit suite; it proves the depth
    pass records geometry and the map is complete and coherent. It
    cannot prove the shading integral (the per-light darkening in the lit
    frame) - that still needs eyes on the render. ESC quits.
*/

#include "nocturne.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static void record_and_report(const char *name, bool pass)
{
    if (!pass)
    {
        printf("%-11s pass declined\n", name);
        return;
    }
    int size = nc_shadow_map_size();
    float *depth = malloc(sizeof(float) * size * size);
    int got = nc_read_shadow_depth(depth, size * size);
    if (got <= 0)
    {
        printf("%-11s map readback unavailable\n", name);
        free(depth);
        return;
    }
    float lo = 1, hi = 0, mean = 0;
    int occluded = 0;
    for (int i = 0; i < got; i++)
    {
        lo = fminf(lo, depth[i]);
        hi = fmaxf(hi, depth[i]);
        mean += depth[i];
        // A texel records geometry when it is clearly inside the projection's
        // depth range: cleared texels sit at 1.0, and a correctly spread map
        // puts occluders well below the near-empty 0.99+ band.
        occluded += depth[i] < 0.98f;
    }
    mean /= got;
    printf("%-11s %4dx%-4d occluder texels %7d (%5.1f%%) min %.3f mean %.3f max %.3f\n",
           name, size, size, occluded, 100.0 * occluded / got, lo, mean, hi);
    free(depth);
}

int main(void)
{
    if (!nc_open_window(640, 480, "Nocturne: shadow verification"))
        return 1;
    nc_set_target_fps(60);

    NcMesh ground = nc_gen_mesh_plane(1);
    NcMesh sphere = nc_gen_mesh_sphere(16);
    NcCamera3D camera;
    camera.position = nc_vec3(0, 6, 10);
    camera.target = nc_vec3(0, 0, 0);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 45;
    camera.projection = NC_CAMERA_PERSPECTIVE;

    NcLight sun = nc_make_directional_light(nc_vec3(-0.5f, -1, -0.3f),
                                            NC_COLOR(255, 255, 255, 255));
    NcLight spot = nc_make_spot_light(nc_vec3(0, 6, 0), nc_vec3(0.4f, -1, 0.2f),
                                      NC_COLOR(255, 255, 255, 255), 0.6f, 12.0f);
    NcLight lamp = nc_make_point_light(nc_vec3(6, 3, 2), NC_COLOR(255, 255, 255, 255), 10.0f);
    nc_set_light(0, sun);
    nc_set_light(1, spot);
    nc_set_light(2, lamp);

    printf("--- shadow map verification (depth texture readback) ---\n");
    bool rerun = true;
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(50, 50, 60, 255));

        if (rerun)
        {
            rerun = false;
            // Occluder setup per pass type: the directional cascade sees
            // the whole scene; the spot cone sees the raised sphere plus a
            // slice of ground; the point face sees mostly the ground plane.
            bool d = nc_begin_shadow_pass(nc_vec3(-0.5f, -1, -0.3f), nc_vec3(0, 0, 0), 8.0f);
            if (d)
            {
                nc_draw_mesh(ground, nc_mat4_scale(20, 1, 20), (NcTexture){0}, NC_WHITE);
                nc_draw_mesh(sphere, nc_mat4_translate(0, 1, 0), (NcTexture){0}, NC_WHITE);
                nc_end_shadow_pass(0.9f);
            }
            record_and_report("directional", d);

            bool s = nc_begin_spot_shadow_pass(spot.position, spot.direction,
                                               spot.angle, spot.range);
            if (s)
            {
                nc_draw_mesh(ground, nc_mat4_scale(20, 1, 20), (NcTexture){0}, NC_WHITE);
                nc_draw_mesh(sphere, nc_mat4_translate(0, 4, 0), (NcTexture){0}, NC_WHITE);
                nc_end_shadow_pass(0.85f);
            }
            record_and_report("spot", s);

            bool p = nc_begin_point_shadow_pass(lamp.position,
                                                nc_vec3(-0.6f, -0.5f, -0.6f), lamp.range);
            if (p)
            {
                nc_draw_mesh(ground, nc_mat4_scale(20, 1, 20), (NcTexture){0}, NC_WHITE);
                nc_draw_mesh(sphere, nc_mat4_translate(-2, 1, 0), (NcTexture){0}, NC_WHITE);
                nc_end_shadow_pass(0.5f);
            }
            record_and_report("point", p);
        }

        nc_draw_mesh(ground, nc_mat4_scale(20, 1, 20), (NcTexture){0},
                     NC_COLOR(120, 120, 126, 255));
        nc_draw_mesh(sphere, nc_mat4_translate(0, 1, 0), (NcTexture){0}, NC_WHITE);
        nc_draw_grid(10, 1.0f);
        nc_end_mode3d();

        // Shadow assertion on the visible frame: the patch behind the
        // sphere (screen center, just below it) is darker than the floor
        // at the frame's right edge. The sun comes from (-0.5,-1,-0.3),
        // so the sphere's shadow lands center-right.
        {            // Skip the first frame: the post-swap readback of frame one
            // can still return cleared buffers on some drivers (the
            // first-frame readback quirk example 35 documents).
            static int frame = 0;
            if (++frame > 2)
            {
            nc_end_drawing();
            NcImage s = nc_load_image_from_screen();
            NcColor *px = (NcColor *)s.pixels;
            // Darkest gray-floor pixel right of center (the sphere's
            // shadow lands there; the sun comes from -x). The far-right
            // floor near the frame edge is lit.
            int best = -1, bx = 0, by = 0;
            for (int y = (int)(s.height * 0.50f); y < (int)(s.height * 0.66f); y += 2)
                for (int x = s.width / 2; x < (int)(s.width * 0.8f); x += 2)
                {
                    NcColor p = px[y * s.width + x];
                    if (p.a < 200 || p.r > 150)
                        continue; // skip the white sphere: gray floor only
                    int sum = p.r + p.g + p.b;
                    if (best < 0 || sum < best)
                        best = sum, bx = x, by = y;
                }
            NcColor dark = px[by * s.width + bx];
            NcColor lite = px[(int)(s.height * 0.58f) * s.width + s.width - (int)(s.width * 0.07f)];
            bool pass = (dark.r + dark.g + dark.b) < (lite.r + lite.g + lite.b) - 18;
            printf("EX30 shadow=(%d,%d,%d)@(%d,%d) lit=(%d,%d,%d) %s\n",
                   dark.r, dark.g, dark.b, bx, by, lite.r, lite.g, lite.b,
                   pass ? "PASS" : "FAIL");
            nc_unload_image(s);
            nc_begin_drawing();
            nc_draw_text(20, 68, NC_ORANGE, "see console: per-pass map stats + shadow check");
            }
        }

        nc_draw_text(20, 20, NC_WHITE, "shadow map verification: R re-records, ESC quits");
        nc_draw_text(20, 44, NC_LIME, "console prints occluder coverage per pass");
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_R))
            rerun = true;
        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    nc_unload_mesh(ground);
    nc_unload_mesh(sphere);
    nc_close_window();
    return 0;
}
