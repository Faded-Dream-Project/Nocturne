/*
    02_input_basics.c - keyboard, mouse and timing.

    Text drawing arrives with the 2D renderer, so this example reports
    activity to the terminal instead: pressed keys, clicks, wheel and a
    once-per-second status line. Watch the window and the terminal.
*/

#include "nocturne.h"

#include <stdio.h>

int main(void)
{
    nc_open_window(640, 360, "Nocturne: input basics");
    nc_set_target_fps(60);

    printf("Click the window, press keys, scroll the wheel.\n");
    printf("ESC (or the title bar X) quits.\n\n");

    int frames = 0; // frames since the last status line
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        nc_clear(NC_DARKGRAY);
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

    nc_close_window();
    return 0;
}
