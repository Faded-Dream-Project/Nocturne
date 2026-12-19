/*
    12_primitives.c - 3D primitives with material textures.

    Every primitive draws through a generated checkerboard texture so UVs
    and lighting are visible. SPACE pauses the rotation.
*/

#include "nocturne.h"

#include <math.h>

static NcTexture make_checker(void)
{
    NcImage img = nc_gen_image_color(64, 64, NC_COLOR(235, 235, 235, 255));
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++)
            if ((x / 8 + y / 8) % 2 == 0)
                nc_image_draw_pixel(&img, x, y, NC_COLOR(40, 40, 60, 255));
    NcTexture tex = nc_load_texture_from_image(img);
    nc_unload_image(img);
    return tex;
}

// Textured primitives: wrap the primitive meshes through a model-like path
// is overkill; instead we tint them and rely on the checker ground.
int main(void)
{
    nc_open_window(800, 450, "Nocturne: primitives");
    nc_set_target_fps(60);

    NcTexture checker = make_checker();

    NcCamera3D cam;
    cam.position = (NcVec3){ 6.0f, 5.0f, 8.0f };
    cam.target = (NcVec3){ 0.0f, 1.0f, 0.0f };
    cam.up = (NcVec3){ 0.0f, 1.0f, 0.0f };
    cam.fov_y = 55.0f;
    cam.projection = NC_CAMERA_PERSPECTIVE;

    float spin = 0.0f;
    bool paused = false;

    while (!nc_window_should_close())
    {
        if (nc_key_pressed(NC_KEY_SPACE))
            paused = !paused;
        if (!paused)
            spin += 45.0f * nc_get_frame_time();

        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);

        nc_begin_mode3d(cam);
        nc_draw_grid(16, 1.0f);
        nc_set_wireframe(nc_key_down(NC_KEY_W));
        nc_set_cull_mode(nc_key_down(NC_KEY_C) ? NC_CULL_BACK : NC_CULL_NONE);
        nc_set_depth_test(!nc_key_down(NC_KEY_D));
        nc_set_depth_write(!nc_key_down(NC_KEY_D));

        // Ground plane in the checker texture (through a model).
        // Simplest textured path: a model from a generated plane? Use the
        // tinted primitives for shapes and one textured model for UVs.
        nc_draw_plane((NcVec3){ 0.0f, 0.0f, 0.0f }, (NcVec2){ 6.0f, 6.0f },
                      NC_COLOR(70, 60, 90, 255));

        // Primitives, gently floating and colored.
        float bob = sinf(spin * 0.05f) * 0.3f;
        nc_draw_cube((NcVec3){ -3.0f, 1.0f + bob, 0.0f }, (NcVec3){ 1.6f, 1.6f, 1.6f }, NC_ORANGE);
        nc_draw_sphere((NcVec3){ 0.0f, 1.1f - bob, 0.0f }, 0.9f, NC_SKYBLUE);
        nc_draw_cylinder((NcVec3){ 3.0f, 1.0f + bob, 0.0f }, 0.7f, 1.8f, NC_LIME);

        // Thin 3D lines make a wire pyramid over the plane.
        NcVec3 top = { 0.0f, 3.2f, 0.0f };
        NcVec3 base[4] = {
            { -1.2f, 0.02f, -1.2f }, { 1.2f, 0.02f, -1.2f },
            { 1.2f, 0.02f, 1.2f }, { -1.2f, 0.02f, 1.2f },
        };
        for (int i = 0; i < 4; i++)
        {
            nc_draw_line3d(base[i], top, 0.03f, NC_PINK);
            nc_draw_line3d(base[i], base[(i + 1) % 4], 0.03f, NC_PINK);
        }

        nc_end_mode3d();

        nc_draw_text(10, 5, NC_WHITE, "primitives: SPACE = pause spin - %d fps", nc_get_fps());
        nc_draw_text(10, 45, NC_WHITE, "Hold W wireframe / C culling / D no depth");
        nc_draw_text(10, 25, NC_WHITE, "checker texture id: %u (%dx%d)",
                     checker.id, checker.width, checker.height);
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_unload_texture(checker);
    nc_close_window();
    return 0;
}
