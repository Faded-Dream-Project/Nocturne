// Read directional, spot and point shadow maps on startup and on R.
// Only the last map is active, so finish with the sun used for the preview.
#include "nocturne.h"
#include "shadow_check.h"

#include <math.h>
#include <stdlib.h>

static void draw_caster(NcMesh sphere)
{
    nc_draw_mesh(sphere, nc_mat4_translate(0, 1.5f, 0), (NcTexture){0}, NC_WHITE);
}

static void record_and_report(const char *name, bool open, NcMesh sphere)
{
    if (!open)
    {
        printf("%-11s pass declined\n", name);
        return;
    }
    // Leave the receiver out of the depth map so background texels really
    // are empty and the coverage measures just the sphere.
    draw_caster(sphere);
    nc_end_shadow_pass(0.9f);
    int size = nc_shadow_map_size();
    float *depth = malloc(sizeof(float) * size * size);
    int got = depth ? nc_read_shadow_depth(depth, size * size) : 0;
    if (got <= 0)
    {
        printf("%-11s map readback unavailable\n", name);
        free(depth);
        return;
    }
    float lo = 1, hi = 0;
    double sum = 0;
    int occluded = 0;
    for (int i = 0; i < got; ++i)
    {
        lo = fminf(lo, depth[i]);
        hi = fmaxf(hi, depth[i]);
        sum += depth[i];
        occluded += depth[i] < 0.999f;
    }
    printf("%-11s %4dx%-4d occluder texels %7d (%5.1f%%) min %.3f mean %.3f max %.3f %s\n",
           name, size, size, occluded, 100.0 * occluded / got, lo, sum / got, hi,
           occluded > 0 && occluded < got ? "PASS" : "FAIL");
    free(depth);
}

int main(void)
{
    if (!nc_open_window(640, 480, "Nocturne: shadow verification"))
        return 1;
    nc_set_target_fps(60);
    NcMesh sphere = nc_gen_mesh_sphere(24);
    NcCamera3D camera = {{0, 6, 10}, {0, 0, 0}, {0, 1, 0}, 45, NC_CAMERA_PERSPECTIVE};
    NcLight sun = nc_make_directional_light(nc_vec3(-1, -1, -0.3f), NC_WHITE);
    NcLight spot = nc_make_spot_light(nc_vec3(0, 6, 0), nc_vec3(0.2f, -1, 0.1f),
                                      NC_WHITE, 0.6f, 12.0f);
    NcLight lamp = nc_make_point_light(nc_vec3(6, 3, 2), NC_WHITE, 12.0f);
    nc_set_light(0, sun);
    nc_set_ambient_light(NC_COLOR(50, 50, 60, 255));
    int frame = 0;
    bool active = false, failed = false;
    NcImage reference = {0};
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        if (frame < 5)
            ++frame;
        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        if (frame == 4 || (frame > 4 && nc_key_pressed(NC_KEY_R)))
        {
            nc_set_light(0, spot);
            record_and_report("spot", nc_begin_spot_shadow_pass(spot.position, spot.direction,
                                                               spot.angle, spot.range), sphere);
            nc_set_light(0, lamp);
            record_and_report("point", nc_begin_point_shadow_pass(lamp.position,
                              nc_vec3(-6, -1.5f, -2), lamp.range), sphere);
            nc_set_light(0, sun);
            active = nc_begin_shadow_pass(sun.direction, nc_vec3(0, 0, 0), 8);
            record_and_report("directional", active, sphere);
        }
        nc_draw_plane((NcVec3){0}, (NcVec2){20, 20}, NC_COLOR(150, 150, 158, 255));
        draw_caster(sphere);
        nc_end_mode3d();
        nc_draw_text(20, 20, NC_WHITE, "Shadow verification: R re-records, ESC quits");
        nc_draw_text(20, 44, NC_LIME, "Console: spot, point and directional depth coverage");
        if (frame > 3 && !active)
            nc_draw_text(20, 68, NC_ORANGE, "Directional shadow pass unavailable");
        nc_end_drawing();
        if (frame == 3)
            reference = nc_load_image_from_screen();
        if (frame == 4)
        {
            failed = active && !check_shadow("EX30 directional", reference);
            nc_unload_image(reference);
            reference = (NcImage){0};
        }
        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }
    nc_unload_image(reference);
    nc_unload_mesh(sphere);
    nc_close_window();
    return failed ? 1 : 0;
}
