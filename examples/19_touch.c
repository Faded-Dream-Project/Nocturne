/* A resizable mobile example with desktop mouse fallback. */
#include "nocturne.h"
#include <stddef.h>

static void lifecycle(bool paused, void *user)
{
    if (!paused)
        ++*(int *)user;
}

int main(void)
{
    if (!nc_open_window_ex(800, 450, "Nocturne - touch", NC_FLAG_VSYNC))
        return 1;
    int resumes = 0;
    nc_set_lifecycle_callback(lifecycle, &resumes);
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);
        float w = (float)nc_get_window_width(), h = (float)nc_get_window_height();
        int count = nc_get_touch_count();
        float r = (w < h ? w : h) * 0.075f;
        nc_draw_rectangle_gradient((NcRect){0, 0, w, h}, NC_NOCTURNE, NC_NOCTURNE,
                                   NC_COLOR(23, 35, 75, 255), NC_COLOR(50, 23, 73, 255));
        for (int i = 0; i < count; i++)
        {
            NcTouch touch;
            if (!nc_get_touch(i, &touch))
                continue;
            NcVec2 p = touch.position;
            NcColor tint = touch.id % 2 ? NC_SKYBLUE : NC_ORANGE;
            nc_draw_line(w/2, h/2, p.x, p.y, 3, tint);
            nc_draw_circle(p.x, p.y, r, nc_fade(tint, 0.3f));
            nc_draw_circle_lines(p.x, p.y, r, 3, tint);
        }
        if (!count && nc_mouse_button_down(NC_MOUSE_BUTTON_LEFT))
            nc_draw_circle(nc_get_mouse_x(), nc_get_mouse_y(), r, NC_SKYBLUE);
        nc_draw_text(24, 50, NC_WHITE, "Touches %d   Resumes %d", count, resumes);
        nc_draw_text(24, 76, NC_SKYBLUE, "Touch or click to draw");
        nc_end_drawing();
        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }
    nc_set_lifecycle_callback(NULL, NULL);
    nc_close_window();
    return 0;
}
