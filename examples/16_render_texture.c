/*
    16_render_texture.c - offscreen targets

    A rotating 3D scene is rendered into a 256x256 NcRenderTexture once per
    frame, then that texture is drawn three ways: full window, inset
    "minimap" and a wide mirror (flipped). Stats in the corner show what
    the GPU sees.
*/

#include "nocturne.h"

#include <math.h>

int main(void)
{
    nc_open_window(800, 450, "Nocturne: render textures");
    nc_set_target_fps(60);

    NcRenderTexture target = nc_load_render_texture_msaa(256, 256, 4);
    NcRenderTexture overlay = nc_load_render_texture(128, 128);

    nc_set_texture_filter(target.texture, NC_FILTER_LINEAR);
    NcShader effects[4];
    for (int i = 0; i < 4; i++)
        effects[i] = nc_load_post_effect((NcPostEffect)i);
    const char *names[] = { "Vignette", "CRT", "Bloom", "FXAA" };
    int effect = 0;

    NcCamera3D camera = { 0 };
    camera.position = nc_vec3(6.0f, 4.0f, 6.0f);
    camera.target = nc_vec3(0.0f, 0.0f, 0.0f);
    camera.up = nc_vec3(0.0f, 1.0f, 0.0f);
    camera.fov_y = 45.0f;
    camera.projection = NC_CAMERA_PERSPECTIVE;

    nc_set_light(0, nc_make_directional_light(nc_vec3(-0.4f, -1.0f, -0.3f), NC_WHITE));
    nc_set_ambient_light(NC_COLOR(30, 30, 50, 255));

    while (!nc_window_should_close())
    {
        float t = (float)nc_get_time();

        // --- draw the 3D world into the main target ---
        nc_begin_drawing();
        nc_begin_texture_mode(target);
        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_draw_grid(10, 1.0f);
        nc_draw_cube(nc_vec3(0.0f, 0.5f + 0.5f * sinf(t * 2.0f), 0.0f), nc_vec3(1, 1, 1), NC_ORANGE);
        nc_draw_sphere(nc_vec3(sinf(t) * 3.0f, 0.7f, cosf(t) * 3.0f), 0.6f, NC_SKYBLUE);
        nc_end_mode3d();
        // 2D HUD inside the target proves both pipelines share it.
        nc_draw_rectangle_lines(4, 4, 248, 248, 1.0f, NC_DARKGRAY);
        nc_end_texture_mode();

        // --- a tiny 2D scene into a second target ---
        nc_begin_texture_mode(overlay);
        nc_clear(NC_BLACK);
        for (int i = 0; i < 8; i++)
        {
            float a = t * 2.0f + i * (3.14159265f / 4.0f);
            nc_draw_circle(64 + cosf(a) * 40.0f, 64 + sinf(a) * 40.0f, 6.0f, NC_PINK);
        }
        nc_end_texture_mode();

        // --- compose on screen: main view, minimap, flipped mirror ---
        nc_clear(NC_NOCTURNE);
        if (nc_key_pressed(NC_KEY_SPACE))
            effect = (effect + 1) % 4;
        nc_draw_fullscreen_pass(target.texture, effects[effect]);
        nc_draw_text(10, 32, NC_WHITE, "SPACE effect: %s / %dx MSAA", names[effect], target.samples);
        nc_draw_texture_pro(overlay.texture, (NcRect){ 0, 0, 128, 128 },
                            (NcRect){ 560, 40, 224, 224 }, nc_vec2(0, 0), 0.0f, NC_WHITE);
        nc_draw_rectangle(560, 280, 224, 140, NC_DARKGRAY);
        // Negative height flips: the classic mirror.
        nc_draw_texture_pro(target.texture, (NcRect){ 0, 0, 256, 256 },
                            (NcRect){ 568, 288, 208, -124 }, nc_vec2(0, 0), 0.0f, NC_WHITE);

        nc_draw_text(10, 10, NC_SOFTWHITE,
                     "render textures | %d draw calls, %d triangles, %d state changes",
                     nc_get_render_stats().draw_calls, nc_get_render_stats().triangles,
                     nc_get_render_stats().state_changes);
        nc_end_drawing();
    }

    for (int i = 0; i < 4; i++)
        nc_unload_shader(effects[i]);
    nc_unload_render_texture(target);
    nc_unload_render_texture(overlay);
    nc_close_window();
    return 0;
}
