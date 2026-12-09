/*
    05_sprite.c - sprites: texture + source rect + pivot.

    A sprite remembers which part of a texture to draw and which point of it
    to use as the anchor, which makes rotation and orbiting easy.
*/

#include "nocturne.h"

#include <math.h>

int main(void)
{
    nc_open_window(800, 450, "Nocturne: sprites");
    nc_set_target_fps(60);

    // An 48x48 "comet": dark core with a bright rim.
    NcImage img = nc_gen_image_color(48, 48, NC_TRANSPARENT);
    for (int y = 0; y < 48; y++)
    {
        for (int x = 0; x < 48; x++)
        {
            float dx = x - 23.5f, dy = y - 23.5f;
            float d = sqrtf(dx * dx + dy * dy);
            if (d < 12.0f)
                nc_image_draw_pixel(&img, x, y, NC_COLOR(90, 60, 200, 255));
            else if (d < 20.0f)
                nc_image_draw_pixel(&img, x, y, NC_COLOR(180, 160, 255, 255 - (int)d * 8));
        }
    }

    NcTexture tex = nc_load_texture_from_image(img);
    nc_unload_image(img);

    // Whole texture as a sprite, pivot in the center.
    NcRect full = { 0.0f, 0.0f, 0.0f, 0.0f };
    NcSprite comet = nc_make_sprite(tex, full, (NcVec2){ 24.0f, 24.0f });

    while (!nc_window_should_close())
    {
        float t = (float)nc_get_time();
        nc_begin_drawing();
        nc_clear(NC_COLOR(10, 8, 20, 255));

        // Two comets orbiting a star, spinning as they go.
        NcVec2 star = { 400.0f, 225.0f };
        nc_draw_circle(star.x, star.y, 26.0f, NC_ORANGE);

        for (int i = 0; i < 2; i++)
        {
            float phase = t * (1.4f + i * 0.5f) + (float)i * 3.14159f;
            float orbit = 110.0f + i * 60.0f;
            NcVec2 pos = { star.x + cosf(phase) * orbit, star.y + sinf(phase) * orbit * 0.6f };
            nc_draw_sprite(comet, pos.x, pos.y, phase * 180.0f, 1.0f, NC_WHITE);

            // Trail: the same sprite, faded and smaller.
            for (int j = 1; j <= 4; j++)
            {
                float back = phase - 0.12f * j;
                nc_draw_sprite(comet,
                               star.x + cosf(back) * orbit,
                               star.y + sinf(back) * orbit * 0.6f,
                               back * 180.0f, 1.0f - 0.18f * j,
                               nc_fade(NC_VIOLET, 0.7f));
            }
        }

        // Grow/shrink with the mouse wheel.
        // (wheel feedback printed in the title for simplicity)

        nc_draw_text(10, 5, NC_WHITE, "sprites - %d fps", nc_get_fps());
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_unload_texture(tex);
    nc_close_window();
    return 0;
}
