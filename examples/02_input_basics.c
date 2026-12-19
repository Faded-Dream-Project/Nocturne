/*
    02_input_basics.c - keyboard, mouse and timing.

    Draw to a small virtual canvas and map the pointer back into it.
    Resize the window or press F11 to try fullscreen on desktop.
*/

#include "nocturne.h"

#include <stdio.h>

int main(void)
{
    nc_open_window_ex(640, 360, "Nocturne: input basics", NC_FLAG_MSAA_4X);
    NcRenderTexture canvas = nc_load_render_texture(320, 180);
    NcImage icon = nc_gen_image_color(32, 32, NC_SKYBLUE);
    nc_set_window_icon(icon);
    nc_unload_image(icon);
    NcMonitorInfo primary = nc_get_monitor_info(0);
    printf("Primary display %d x %d at %d Hz\n", primary.width, primary.height, primary.refresh_rate);
    bool borderless = false;
    nc_set_target_fps(60);

    printf("Click the window, press keys, scroll the wheel.\n");
    printf("ESC (or the title bar X) quits.\n\n");

    int frames = 0; // frames since the last status line
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        if (nc_key_pressed(NC_KEY_F11))
            nc_set_window_fullscreen(!nc_is_window_fullscreen(), 0);
        if (nc_key_pressed(NC_KEY_B))
        {
            borderless = !borderless;
            nc_set_window_borderless(borderless);
        }
        if (nc_key_pressed(NC_KEY_V))
            nc_set_adaptive_vsync();
        NcVec2 mouse = nc_window_to_virtual(nc_get_mouse_position(), 320, 180, true);
        nc_clear(NC_BLACK);
        nc_begin_texture_mode(canvas);
        nc_clear(NC_NOCTURNE);
        nc_draw_text(12, 12, NC_WHITE, "F11 fullscreen   B border   V sync");
        nc_draw_text(12, 36, NC_SKYBLUE, "Pointer %.0f, %.0f", mouse.x, mouse.y);
        nc_draw_circle(mouse.x, mouse.y, 4, NC_ORANGE);
        nc_end_texture_mode();
        NcRect dst = nc_get_letterbox_rect(320, 180, true);
        nc_draw_texture_pro(canvas.texture, (NcRect){0}, dst, (NcVec2){0}, 0, NC_WHITE);
        nc_end_drawing();

        // Keys that went down since the previous frame.
        for (int key = NC_KEY_NONE + 1; key < NC_KEY_COUNT; key++)
        {
            if (nc_key_pressed((NcKey)key))
                printf("key pressed: %d\n", key);
        }

        if (nc_mouse_button_pressed(NC_MOUSE_BUTTON_LEFT))
        {
            NcVec2 p = nc_get_mouse_position();
            printf("left click at (%.0f, %.0f)\n", p.x, p.y);
        }

        if (nc_get_mouse_wheel() != 0.0f)
            printf("wheel: %+.2f\n", nc_get_mouse_wheel());

        if (++frames >= 60) // once per second at 60 FPS
        {
            frames = 0;
            printf("mouse (%3.0f, %3.0f)   fps %d\n",
                   nc_get_mouse_x(), nc_get_mouse_y(), nc_get_fps());
        }

        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_unload_render_texture(canvas);
    nc_close_window();
    return 0;
}
