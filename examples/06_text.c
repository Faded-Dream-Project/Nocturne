/*
    06_text.c - fonts and text drawing.

    Shows the built-in font, scaling, spacing, printf formatting and
    measuring. If a system TTF is available it also bakes a custom font
    (pass a path as the first argument to use your own).
*/

#include "nocturne.h"

#include <stdio.h>

#define TTF_FALLBACK "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"

int main(int argc, char **argv)
{
    nc_open_window(800, 450, "Nocturne: text");
    nc_set_target_fps(60);

    // Optional: a custom-baked font.
    const char *ttf_path = (argc > 1) ? argv[1] : TTF_FALLBACK;
    NcFont custom = nc_load_font(ttf_path, 24);
    bool have_custom = custom.base_size > 0;
    if (!have_custom)
        printf("no custom font at %s; staying with the built-in one\n", ttf_path);

    while (!nc_window_should_close())
    {
        float t = (float)nc_get_time();
        nc_begin_drawing();
        nc_clear(NC_COLOR(24, 20, 37, 255));

        // The built-in font, printf-style.
        nc_draw_text(20, 20, NC_WHITE, "built-in font, %d fps", nc_get_fps());

        // Scaled and colored.
        nc_draw_text_ex(nc_load_font_default(), 20, 50, 32.0f, 0.0f,
                        NC_SKYBLUE, "scaled 32 px");
        nc_draw_text_ex(nc_load_font_default(), 20, 90, 32.0f, 4.0f,
                        NC_LIME, "letter-spaced");

        // Custom font with its own size.
        if (have_custom)
        {
            nc_draw_text_ex(custom, 20, 140, 24.0f, 0.0f,
                            NC_ORANGE, "custom font baked at 24 px");
            nc_draw_text_ex(custom, 20, 170, 12.0f, 0.0f,
                            nc_fade(NC_ORANGE, 0.7f), "the same font, squeezed to 12 px");
        }

        // Centered text: measure, then offset by half the width.
        const char *msg = "centered on the window";
        int w = nc_measure_text(msg, 20.0f);
        nc_draw_text_ex(nc_load_font_default(),
                        (nc_get_window_width() - w) / 2, 240, 20.0f, 0.0f,
                        NC_MAGENTA, "%s", msg);

        // Multiline + a rainbow row.
        nc_draw_text(20, 300, NC_GRAY,
                     "line one\nline two (\\n works)");
        const char *rainbow = "NOCTURNE";
        int rx = 20;
        for (const char *p = rainbow; *p; p++)
        {
            int cw = nc_measure_text((char[]){ *p, '\0' }, 24.0f);
            int hue = (int)(t * 60.0f + (p - rainbow) * 25.0f) % 256;
            nc_draw_text_ex(nc_load_font_default(), rx, 340, 24.0f, 0.0f,
                            NC_COLOR(hue, 200, 255 - hue / 2, 255), "%c", *p);
            rx += cw + 2;
        }

        nc_draw_text(20, 420, NC_DARKGRAY, "ESC quits");
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    if (have_custom)
        nc_unload_font(custom);
    nc_close_window();
    return 0;
}
