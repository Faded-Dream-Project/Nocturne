/*
    03_shapes.c - the shape zoo, animated.

    Every shape primitive in one screen: rectangles, lines, circles, rings,
    triangles, polygons. Colors pulse over time.
*/

#include "nocturne.h"

#include <math.h>

int main(void)
{
    nc_open_window(800, 450, "Nocturne: shapes");
    nc_set_target_fps(60);

    while (!nc_window_should_close())
    {
        float t = (float)nc_get_time();
        nc_begin_drawing();

        nc_clear(NC_COLOR(24, 20, 37, 255));

        // Rectangle, filled and outlined.
        nc_draw_rectangle(20, 20, 140, 80, NC_MAROON);
        nc_draw_rectangle_lines(20, 20, 140, 80, 2.0f, NC_ORANGE);

        // Lines of growing thickness.
        for (int i = 0; i < 6; i++)
            nc_draw_line(190, 25 + i * 14, 330, 32 + i * 14, 1.0f + (float)i,
                         NC_COLOR(120, 180 + i * 12, 255, 255));

        // Circles: filled, outlined, with a slice missing.
        float pulse = 30.0f + 8.0f * sinf(t);
        nc_draw_circle(100, 220, pulse, NC_SKYBLUE);
        nc_draw_circle_lines(220, 220, 50.0f, 3.0f, NC_LIME);
        nc_draw_ring(340, 220, 26.0f, 46.0f, -90.0f + t * 40.0f, 180.0f + t * 40.0f,
                     48, NC_MAGENTA);

        // Ellipse and regular polygons.
        nc_draw_ellipse(460, 220, 60.0f, 28.0f, NC_VIOLET);
        for (int i = 0; i < 3; i++)
            nc_draw_polygon(580 + i * 70, 220, 5 + i, 28.0f, t * 30.0f * (1.0f + i),
                            NC_COLOR(255, 200 - i * 40, 100, 255));

        // Triangles breathing in and out.
        float breathe = 24.0f + 6.0f * sinf(t * 2.0f);
        nc_draw_triangle((NcVec2){ 700, 340 }, (NcVec2){ 700 - breathe, 390 },
                         (NcVec2){ 700 + breathe, 390 }, NC_CYAN);
        nc_draw_triangle_lines((NcVec2){ 700, 340 }, (NcVec2){ 700 - breathe, 390 },
                               (NcVec2){ 700 + breathe, 390 }, 2.0f, NC_WHITE);

        // Same backdrop, three different blend equations.
        nc_draw_rectangle(40, 310, 540, 92, NC_COLOR(94, 89, 150, 255));
        nc_set_blend_mode(NC_BLEND_PREMULTIPLIED);
        nc_draw_circle(130, 346, 28, NC_COLOR(128, 48, 16, 128));
        nc_set_blend_mode(NC_BLEND_SUBTRACT);
        nc_draw_circle(310, 346, 28, NC_COLOR(255, 96, 32, 128));
        nc_set_blend_custom(NC_FACTOR_ONE, NC_FACTOR_ONE, NC_EQUATION_ADD);
        nc_draw_circle(490, 346, 28, NC_COLOR(128, 48, 16, 128));
        nc_set_blend_mode(NC_BLEND_ALPHA);
        nc_draw_text(72, 380, NC_WHITE, "Premultiplied");
        nc_draw_text(276, 380, NC_WHITE, "Subtract");
        nc_draw_text(446, 380, NC_WHITE, "Custom add");

        // Mask a rectangle with a circle on windows that provide stencil.
        if (nc_clear_stencil())
        {
            nc_set_stencil_mode(NC_STENCIL_WRITE, 1);
            nc_draw_circle(620, 354, 28, NC_VIOLET);
            nc_set_stencil_mode(NC_STENCIL_EQUAL, 1);
            nc_draw_rectangle(590, 350 + 16 * sinf(t), 60, 32, NC_SKYBLUE);
            nc_set_stencil_mode(NC_STENCIL_OFF, 0);
        }

        // Single pixels sprinkled at the bottom.
        for (int i = 0; i < 40; i++)
            nc_draw_pixel(60 + i * 17, 420, NC_COLOR(255, 255, 0, 255 - i * 4));

        nc_draw_text(10, 5, NC_WHITE,
                     "shapes: %d fps (ESC quits)", nc_get_fps());
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_close_window();
    return 0;
}
