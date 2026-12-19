/*
    04_textures.c - loading, drawing, flipping and scaling textures.

    The texture is built procedurally at startup (a checkerboard with a
    colored border), so the example needs no asset files.
*/

#include "nocturne.h"

int main(void)
{
    nc_open_window(800, 450, "Nocturne: textures");
    nc_set_target_fps(60);

    // Build a 64x64 checkerboard image and paint a border onto it.
    NcImage img = nc_gen_image_color(64, 64, NC_COLOR(240, 240, 240, 255));
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++)
            if ((x / 8 + y / 8) % 2 == 0)
                nc_image_draw_pixel(&img, x, y, NC_NOCTURNE);
    for (int i = 0; i < 64; i++)
    {
        nc_image_draw_pixel(&img, i, 0, NC_ORANGE);
        nc_image_draw_pixel(&img, i, 63, NC_ORANGE);
        nc_image_draw_pixel(&img, 0, i, NC_ORANGE);
        nc_image_draw_pixel(&img, 63, i, NC_ORANGE);
    }

    NcTexture tex = nc_load_texture_from_image(img);
    nc_unload_image(img);
    nc_generate_texture_mipmaps(&tex);
    nc_set_texture_filter(tex, NC_FILTER_TRILINEAR);
    int anisotropy = nc_set_texture_anisotropy(tex, 8);

    // A single BC1 block with alternating cyan and blue rows.
    const unsigned char block[8] = { 0xff, 0x07, 0x1f, 0, 0, 0x55, 0, 0x55 };
    NcTexture stripes = nc_load_compressed_texture(block, 8, 4, 4, NC_PIXELFORMAT_BC1_RGB);
    if (stripes.id)
        nc_set_texture_filter(stripes, NC_FILTER_POINT);

    // A sub-rectangle of the checkerboard, drawn four times.
    NcRect src = { 8.0f, 8.0f, 16.0f, 16.0f }; // two by two cells

    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        nc_clear(NC_COLOR(24, 20, 37, 255));

        // Full texture at 1:1.
        nc_draw_texture(tex, 20, 20, NC_WHITE);

        // Same texture, drawn 2x bigger with a yellow tint.
        NcRect dest = { 110, 20, 128.0f, 128.0f };
        NcVec2 pivot = { 0.0f, 0.0f };
        nc_draw_texture_pro(tex, (NcRect){ 0, 0, 0, 0 }, dest, pivot, 0.0f, NC_COLOR(255, 230, 120, 255));

        // Sub-rectangle, spinning around its own center.
        float t = (float)nc_get_time();
        dest = (NcRect){ 300, 84, 96.0f, 96.0f };
        pivot = (NcVec2){ 48.0f, 48.0f };
        nc_draw_texture_pro(tex, src, dest, pivot, t * 60.0f, NC_WHITE);

        // Horizontal flip (negative destination width).
        dest = (NcRect){ 450, 84, -128.0f, 128.0f };
        nc_draw_texture_pro(tex, (NcRect){ 0, 0, 0, 0 }, dest, pivot, 0.0f, NC_SKYBLUE);

        // Vertical flip.
        dest = (NcRect){ 600, 84, 128.0f, -128.0f };
        nc_draw_texture_pro(tex, (NcRect){ 0, 0, 0, 0 }, dest, pivot, 0.0f, NC_PINK);

        // Sample beyond the image edges, then shrink the tiles with mipmaps.
        NcRect tiles = { t * 32, 0, 512, 256 };
        nc_set_texture_wrap(tex, NC_WRAP_REPEAT);
        nc_draw_texture_pro(tex, tiles, (NcRect){20, 260, 360, 144}, (NcVec2){0}, 0, NC_WHITE);
        nc_set_texture_wrap(tex, NC_WRAP_MIRROR);
        nc_draw_texture_pro(tex, tiles, (NcRect){420, 260, 360, 144}, (NcVec2){0}, 0, NC_WHITE);
        nc_set_texture_wrap(tex, NC_WRAP_CLAMP);
        nc_draw_text(20, 234, NC_WHITE, "Repeat / %d mip levels", tex.mipmaps);
        nc_draw_text(420, 234, NC_WHITE, "Mirror / %dx anisotropy", anisotropy);

        if (stripes.id)
        {
            nc_draw_texture_pro(stripes, (NcRect){0}, (NcRect){20, 414, 24, 24},
                                (NcVec2){0}, 0, NC_WHITE);
            nc_draw_text(56, 418, NC_WHITE, "BC1 / 8 bytes");
        }

        // Screenshot on S: saves what is on screen right now.
        if (nc_key_pressed(NC_KEY_S))
            nc_take_screenshot("nocturne_screenshot.png");

        nc_draw_text(10, 5, NC_WHITE,
                     "textures (S = screenshot) - %d fps", nc_get_fps());
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_unload_texture(stripes);
    nc_unload_texture(tex);
    nc_close_window();
    return 0;
}
