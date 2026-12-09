/*
    nc_window.c - window properties (title, size, position)
*/

#include "nc_internal.h"

void nc_set_window_title(const char *title)
{
    if (nc.ready && title)
        glfwSetWindowTitle(nc.window, title);
}

void nc_set_window_size(int width, int height)
{
    if (!nc.ready)
        return;
    glfwSetWindowSize(nc.window, width, height);
    nc.window_width = width;
    nc.window_height = height;
}

void nc_set_window_position(int x, int y)
{
    if (nc.ready)
        glfwSetWindowPos(nc.window, x, y);
}

int nc_get_window_width(void)
{
    return nc.ready ? nc.window_width : 0;
}

int nc_get_window_height(void)
{
    return nc.ready ? nc.window_height : 0;
}
