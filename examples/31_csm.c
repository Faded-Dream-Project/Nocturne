// Cascaded sun shadows. +/- changes the split count, R repeats the atlas
// readback. Record one set of casters per tile, then draw the lit scene.
#include "nocturne.h"
#include "shadow_check.h"

#include <stdlib.h>

static void report_atlas(int splits)
{
    int size = nc_shadow_map_size();
    if (size <= 0)
        return;
    int width = size * splits;
    float *depth = malloc(sizeof(float) * width * size);
    if (!depth || nc_read_shadow_depth(depth, width * size) != width * size)
    {
        printf("EX31: atlas readback unavailable\n");
        free(depth);
        return;
    }
    int step = size > 256 ? size / 256 : 1;
    for (int s = 0; s < splits; ++s)
    {
        int occluded = 0, samples = 0;
        float lo = 1;
        for (int y = 0; y < size; y += step)
            for (int x = 0; x < size; x += step)
            {
                float d = depth[y * width + s * size + x];
                occluded += d < 0.999f;
                if (d < lo)
                    lo = d;
                ++samples;
            }
        printf("cascade %d: %6d / %6d sampled texels occluded, min depth %.3f\n",
               s, occluded, samples, lo);
    }
    free(depth);
}

static void draw_pillars(NcMesh pillar)
{
    // Stagger the bases in view depth; keep the near pillar short enough
    // to see its top and its entire shadow without hiding the far pillars.
    static const NcVec3 bases[] = {{-6, 0, -8}, {-1.6f, 0, -1}, {1, 0, 5}, {1.6f, 0, 10.5f}};
    static const float heights[] = {4, 3.6f, 2.8f, 1.8f};
    for (int i = 0; i < 4; ++i)
    {
        float h = heights[i];
        NcMat4 position = nc_mat4_translate(bases[i].x, h * 0.5f, bases[i].z);
        NcMat4 scale = nc_mat4_scale(h * 0.16f, h, h * 0.16f);
        nc_draw_mesh(pillar, nc_mat4_multiply(position, scale), (NcTexture){0}, NC_WHITE);
    }
}

int main(void)
{
    if (!nc_open_window(800, 520, "Nocturne: cascaded shadows"))
        return 1;
    nc_set_target_fps(60);
    NcMesh pillar = nc_gen_mesh_cylinder(24);
    NcCamera3D camera = {{0, 3.2f, 14}, {0, -1, 0}, {0, 1, 0}, 58, NC_CAMERA_PERSPECTIVE};
    NcVec3 sun = {-0.75f, -1, -0.3f};
    nc_set_light(0, nc_make_directional_light(sun, NC_COLOR(255, 255, 250, 255)));
    nc_set_ambient_light(NC_COLOR(55, 55, 65, 255));

    int splits = 4, frame = 0;
    bool report = true, failed = false;
    NcImage reference = {0};
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        if (frame < 5)
            ++frame;
        int previous = splits;
        if (splits < 4 && (nc_key_pressed(NC_KEY_KP_ADD) || nc_key_pressed(NC_KEY_EQUAL)))
            ++splits;
        if (splits > 1 && (nc_key_pressed(NC_KEY_KP_SUBTRACT) || nc_key_pressed(NC_KEY_MINUS)))
            --splits;
        report |= previous != splits || nc_key_pressed(NC_KEY_R);
        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        bool open = frame > 3 && nc_begin_cascaded_shadow_pass(sun, nc_vec3(0, 0, 0), 16, &camera, splits);
        if (open)
        {
            do
            {
                draw_pillars(pillar);
            } while (nc_next_shadow_cascade());
            nc_end_shadow_pass(0.9f);
            // Reading a four-tile atlas transfers up to 64 MiB from the GPU.
            if (report)
                report_atlas(splits);
            report = false;
        }
        nc_draw_plane((NcVec3){0}, (NcVec2){30, 30}, NC_COLOR(150, 150, 158, 255));
        draw_pillars(pillar);
        nc_end_mode3d();
        nc_draw_text(20, 20, NC_WHITE, "cascades: %d   +/- change splits   R report atlas   ESC quit", splits);
        if (frame > 3 && !open)
            nc_draw_text(20, 44, NC_ORANGE, "Shadow pass unavailable");
        nc_end_drawing();

        if (frame == 3)
            reference = nc_load_image_from_screen();
        if (frame == 4)
        {
            failed = open && !check_shadow("EX31 cascades", reference);
            nc_unload_image(reference);
            reference = (NcImage){0};
        }
        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }
    nc_unload_image(reference);
    nc_unload_mesh(pillar);
    nc_close_window();
    return failed ? 1 : 0;
}
