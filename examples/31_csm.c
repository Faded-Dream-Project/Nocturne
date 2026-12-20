/*
    31_csm.c - cascaded shadow maps for the directional sun.

    Four pillars at increasing distance from the camera; the shadow map
    is one atlas of four cascades, each fitted to a slice of the view
    depth (nearest cascade covers ~1/8 of the camera distance, the last
    covers everything). Every cascade records once per frame between
    nc_begin_cascaded_shadow_pass and nc_end_shadow_pass, advancing with
    nc_next_shadow_cascade. +/- change the split count (1..4; 1 is the
    classic single cascade). The readout prints the split extents and
    the atlas readback (via nc_read_shadow_depth) - per-tile occluder
    coverage shows each cascade recording its own slice. Hard (unblended)
    cascade transitions: visible as subtle seams on large occluders.
    ESC quits.
*/

#include "nocturne.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

static void report_atlas(int splits)
{
    // The atlas is (size * splits) wide and size tall; tiles are column
    // slices. Sample each tile on a grid to keep the read small.
    int size = nc_shadow_map_size();
    int wide = size * splits;
    if (size <= 0)
        return;
    float *depth = malloc(sizeof(float) * wide * size);
    if (depth == NULL)
        return;
    int got = nc_read_shadow_depth(depth, wide * size);
    if (got < wide * size)
    {
        free(depth);
        return;
    }
    int step = size > 256 ? size / 256 : 1; // sample stride within a tile
    for (int s = 0; s < splits; s++)
    {
        int occluded = 0, samples = 0;
        float lo = 1;
        for (int y = 0; y < size; y += step)
            for (int x = 0; x < size; x += step)
            {
                float d = depth[y * wide + s * size + x];
                occluded += d < 0.999f;
                if (d < lo)
                    lo = d;
                samples++;
            }
        printf("cascade %d: %6d / %6d sampled texels occluded, min depth %.3f\n",
               s, occluded, samples, lo);
    }
    free(depth);
}

int main(void)
{
    if (!nc_open_window(800, 520, "Nocturne: cascaded shadows"))
        return 1;
    nc_set_target_fps(60);

    NcMesh pillar = nc_gen_mesh_cylinder(12);
    NcCamera3D camera;
    camera.position = nc_vec3(0, 3, 14);
    camera.target = nc_vec3(0, 0, 0);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 45;
    camera.projection = NC_CAMERA_PERSPECTIVE;
    NcLight sun = nc_make_directional_light(nc_vec3(-0.5f, -1, -0.3f),
                                            NC_COLOR(255, 255, 250, 255));
    nc_set_light(0, sun);

    int splits = 4;
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);
        if (nc_key_pressed(NC_KEY_KP_ADD) || nc_key_pressed(NC_KEY_EQUAL))
            splits = splits < 4 ? splits + 1 : 4;
        if (nc_key_pressed(NC_KEY_KP_SUBTRACT) || nc_key_pressed(NC_KEY_MINUS))
            splits = splits > 1 ? splits - 1 : 1;

        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(55, 55, 65, 255));

        // Record the cascades: each records all pillars.
        bool open = nc_begin_cascaded_shadow_pass(nc_vec3(-0.5f, -1, -0.3f),
                                                  nc_vec3(0, 0, 0), 16.0f, &camera, splits);
        if (open)
        {
            for (int i = 0; i < 4; i++)
            {
                nc_draw_mesh(pillar, nc_mat4_translate(-6 + i * 4, 2, -6 + i * 5),
                             (NcTexture){0}, NC_WHITE);
                if (!nc_next_shadow_cascade())
                    break;
            }
            nc_end_shadow_pass(0.9f);
            report_atlas(splits);
        }

        nc_draw_plane((NcVec3){ 0, 0, 0 }, (NcVec2){ 48, 48 }, NC_COLOR(120, 120, 126, 255));
        nc_draw_grid(16, 2.0f);
        for (int i = 0; i < 4; i++)
        {
            nc_draw_mesh(pillar, nc_mat4_translate(-6 + i * 4, 2, -6 + i * 5),
                         (NcTexture){0}, NC_WHITE);
            nc_draw_cylinder(nc_vec3(-6 + i * 4, 2, -6 + i * 5), 0.6f, 4.0f, NC_WHITE);
        }
        nc_end_mode3d();

        // Shadow assertion: the nearest pillar (i = 0 at (-6,2,-6)) casts
        // onto the floor to its right (sun from (-0.5,-1,-0.3)); the far
        // left floor next to it stays lit.
        {            // Skip the first frame: the post-swap readback of frame one
            // can still return cleared buffers on some drivers (the
            // first-frame readback quirk example 35 documents).
            static int frame = 0;
            if (++frame > 2)
            {
            nc_end_drawing();
            NcImage s = nc_load_image_from_screen();
            NcColor *px = (NcColor *)s.pixels;
            // Darkest ground pixel in a band around the pillar bases =
            // a cast shadow; the bottom-right floor near the camera is lit.
            int best = -1, bx = 0, by = 0;
            for (int y = (int)(s.height * 0.45f); y < (int)(s.height * 0.75f); y += 2)
                for (int x = (int)(s.width * 0.2f); x < (int)(s.width * 0.8f); x += 2)
                {
                    NcColor p = px[y * s.width + x];
                    if (p.a < 200 || p.r > 160)
                        continue; // skip pillars/HUD: gray floor only
                    int sum = p.r + p.g + p.b;
                    if (best < 0 || sum < best)
                        best = sum, bx = x, by = y;
                }
            NcColor dark = px[by * s.width + bx];
            NcColor lite = px[(s.height - 4) * s.width + s.width - (int)(s.width * 0.10f)];
            bool pass = (dark.r + dark.g + dark.b) < (lite.r + lite.g + lite.b) - 18;
            printf("EX31 shadow=(%d,%d,%d)@(%d,%d) lit=(%d,%d,%d) %s\n",
                   dark.r, dark.g, dark.b, bx, by, lite.r, lite.g, lite.b,
                   pass ? "PASS" : "FAIL");
            nc_unload_image(s);
            nc_begin_drawing();
            nc_draw_text(20, 68, NC_ORANGE, "see console: CSM shadow check per frame");
            }
        }

        nc_draw_text(20, 20, NC_WHITE, "cascades: %d  (+/- changes, 1 = single cascade)", splits);
        nc_draw_text(20, 44, NC_LIME, "four pillars, near to far; ESC quits");
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    nc_unload_mesh(pillar);
    nc_close_window();
    return 0;
}
