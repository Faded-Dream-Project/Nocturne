/*
    01_hello_window.c - the smallest Nocturne program.

    A window, a clear color, 60 frames per second. This is the whole point of
    the library: a game loop you can read top to bottom.
*/

#include "nocturne.h"

int main(void)
{
    nc_open_window(800, 450, "Nocturne: hello window");
    nc_set_target_fps(60);

    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);
        nc_end_drawing();
    }

    nc_close_window();
    return 0;
}
