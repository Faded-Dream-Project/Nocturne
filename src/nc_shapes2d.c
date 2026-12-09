/*
    nc_shapes2d.c - 2D shape drawing on top of the batch renderer

    Circles, ellipses and polygons are built from triangles; lines and
    outlines from thin rotated quads, so every shape shares one pipeline and
    one texture (the white pixel). Angles are degrees, matching the API.
*/

#include "nc_internal.h"
#include "nc_gl.h"

#include <math.h>

//----------------------------------------------------------------------------------
// Basic shapes
//----------------------------------------------------------------------------------

static void nc__quad_xywh(float x, float y, float w, float h, NcColor color)
{
    NcVertex2D v[4] = {
        nc__vert(x, y, color, 0.0f, 0.0f),
        nc__vert(x + w, y, color, 0.0f, 0.0f),
        nc__vert(x + w, y + h, color, 0.0f, 0.0f),
        nc__vert(x, y + h, color, 0.0f, 0.0f),
    };
    nc__batch_quad(0, v);
}

void nc_draw_pixel(int x, int y, NcColor color)
{
    nc__quad_xywh((float)x, (float)y, 1.0f, 1.0f, color);
}

void nc_draw_rectangle(float x, float y, float width, float height, NcColor color)
{
    nc__quad_xywh(x, y, width, height, color);
}

void nc_draw_rectangle_lines(float x, float y, float width, float height, float thickness, NcColor color)
{
    if (thickness <= 0.0f)
        return;
    // Four bars covering the border area.
    nc__quad_xywh(x, y, width, thickness, color);                                 // top
    nc__quad_xywh(x, y + height - thickness, width, thickness, color);           // bottom
    nc__quad_xywh(x, y + thickness, thickness, height - 2.0f * thickness, color);  // left
    nc__quad_xywh(x + width - thickness, y + thickness, thickness,
                  height - 2.0f * thickness, color);                              // right
}

void nc_draw_line(float x1, float y1, float x2, float y2, float thickness, NcColor color)
{
    if (thickness <= 0.0f)
        return;

    float dx = x2 - x1;
    float dy = y2 - y1;
    float len = sqrtf(dx * dx + dy * dy);
    if (len < 0.00001f)
        return;

    // Unit normal; offset each endpoint by half the thickness.
    float nx = -dy / len * (thickness * 0.5f);
    float ny = dx / len * (thickness * 0.5f);

    NcVertex2D v[4] = {
        nc__vert(x1 + nx, y1 + ny, color, 0.0f, 0.0f),
        nc__vert(x2 + nx, y2 + ny, color, 0.0f, 0.0f),
        nc__vert(x2 - nx, y2 - ny, color, 0.0f, 0.0f),
        nc__vert(x1 - nx, y1 - ny, color, 0.0f, 0.0f),
    };
    nc__batch_quad(0, v);
}

void nc_draw_triangle(NcVec2 a, NcVec2 b, NcVec2 c, NcColor color)
{
    NcVertex2D v[3] = {
        nc__vert(a.x, a.y, color, 0.0f, 0.0f),
        nc__vert(b.x, b.y, color, 0.0f, 0.0f),
        nc__vert(c.x, c.y, color, 0.0f, 0.0f),
    };
    nc__batch_triangle(0, v);
}

void nc_draw_triangle_lines(NcVec2 a, NcVec2 b, NcVec2 c, float thickness, NcColor color)
{
    nc_draw_line(a.x, a.y, b.x, b.y, thickness, color);
    nc_draw_line(b.x, b.y, c.x, c.y, thickness, color);
    nc_draw_line(c.x, c.y, a.x, a.y, thickness, color);
}

//----------------------------------------------------------------------------------
// Round shapes
//----------------------------------------------------------------------------------

// How many segments a circle of this radius needs to look smooth.
static int nc__circle_segments(float radius)
{
    int seg = (int)(radius * 0.7f) + 6;
    if (seg < 6) seg = 6;
    if (seg > 256) seg = 256;
    return seg;
}

static void nc__ellipse_internal(float cx, float cy, float rx, float ry, NcColor color)
{
    if (rx <= 0.0f || ry <= 0.0f)
        return;

    int seg = nc__circle_segments(rx > ry ? rx : ry);
    for (int i = 0; i < seg; i++)
    {
        float a0 = (float)i / seg * 2.0f * (float)NC_PI_INTERNAL;
        float a1 = (float)(i + 1) / seg * 2.0f * (float)NC_PI_INTERNAL;
        NcVertex2D v[3] = {
            nc__vert(cx, cy, color, 0.0f, 0.0f),
            nc__vert(cx + cosf(a0) * rx, cy + sinf(a0) * ry, color, 0.0f, 0.0f),
            nc__vert(cx + cosf(a1) * rx, cy + sinf(a1) * ry, color, 0.0f, 0.0f),
        };
        nc__batch_triangle(0, v);
    }
}

void nc_draw_circle(float center_x, float center_y, float radius, NcColor color)
{
    nc__ellipse_internal(center_x, center_y, radius, radius, color);
}

void nc_draw_ellipse(float center_x, float center_y, float radius_x, float radius_y, NcColor color)
{
    nc__ellipse_internal(center_x, center_y, radius_x, radius_y, color);
}

void nc_draw_circle_lines(float center_x, float center_y, float radius, float thickness, NcColor color)
{
    if (thickness <= 0.0f || radius <= 0.0f)
        return;

    // The outline is a ring: quads between radius-thick/2 and radius+thick/2.
    float inner = radius - thickness * 0.5f;
    float outer = radius + thickness * 0.5f;
    int seg = nc__circle_segments(radius) * 2;
    if (seg > 512)
        seg = 512;

    for (int i = 0; i < seg; i++)
    {
        float a0 = (float)i / seg * 2.0f * (float)NC_PI_INTERNAL;
        float a1 = (float)(i + 1) / seg * 2.0f * (float)NC_PI_INTERNAL;
        NcVertex2D v[4] = {
            nc__vert(center_x + cosf(a0) * inner, center_y + sinf(a0) * inner, color, 0.0f, 0.0f),
            nc__vert(center_x + cosf(a0) * outer, center_y + sinf(a0) * outer, color, 0.0f, 0.0f),
            nc__vert(center_x + cosf(a1) * outer, center_y + sinf(a1) * outer, color, 0.0f, 0.0f),
            nc__vert(center_x + cosf(a1) * inner, center_y + sinf(a1) * inner, color, 0.0f, 0.0f),
        };
        nc__batch_quad(0, v);
    }
}

void nc_draw_ring(float center_x, float center_y, float inner_radius, float outer_radius,
                 float start_angle_deg, float end_angle_deg, int segments, NcColor color)
{
    if (inner_radius < 0.0f || outer_radius <= inner_radius)
        return;
    if (segments <= 0)
        segments = 36;
    if (segments > 512)
        segments = 512;

    float span = (end_angle_deg - start_angle_deg) * ((float)NC_PI_INTERNAL / 180.0f);
    float start = start_angle_deg * ((float)NC_PI_INTERNAL / 180.0f);

    for (int i = 0; i < segments; i++)
    {
        float a0 = start + (float)i / segments * span;
        float a1 = start + (float)(i + 1) / segments * span;
        NcVertex2D v[4] = {
            nc__vert(center_x + cosf(a0) * inner_radius, center_y + sinf(a0) * inner_radius, color, 0.0f, 0.0f),
            nc__vert(center_x + cosf(a0) * outer_radius, center_y + sinf(a0) * outer_radius, color, 0.0f, 0.0f),
            nc__vert(center_x + cosf(a1) * outer_radius, center_y + sinf(a1) * outer_radius, color, 0.0f, 0.0f),
            nc__vert(center_x + cosf(a1) * inner_radius, center_y + sinf(a1) * inner_radius, color, 0.0f, 0.0f),
        };
        nc__batch_quad(0, v);
    }
}

void nc_draw_polygon(float center_x, float center_y, int sides, float radius,
                     float rotation_deg, NcColor color)
{
    if (radius <= 0.0f)
        return;
    if (sides < 3)
        sides = 3;
    if (sides > 64)
        sides = 64;

    float rot = rotation_deg * ((float)NC_PI_INTERNAL / 180.0f);
    for (int i = 0; i < sides; i++)
    {
        float a0 = rot + (float)i / sides * 2.0f * (float)NC_PI_INTERNAL;
        float a1 = rot + (float)(i + 1) / sides * 2.0f * (float)NC_PI_INTERNAL;
        NcVertex2D v[3] = {
            nc__vert(center_x, center_y, color, 0.0f, 0.0f),
            nc__vert(center_x + cosf(a0) * radius, center_y + sinf(a0) * radius, color, 0.0f, 0.0f),
            nc__vert(center_x + cosf(a1) * radius, center_y + sinf(a1) * radius, color, 0.0f, 0.0f),
        };
        nc__batch_triangle(0, v);
    }
}
