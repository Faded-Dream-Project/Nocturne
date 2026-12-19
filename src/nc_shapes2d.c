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

void nc_draw_rectangle_gradient(NcRect r, NcColor tl, NcColor tr, NcColor br, NcColor bl)
{
    NcVertex2D corners[4] = {
        nc__vert(r.x, r.y, tl, 0, 0),
        nc__vert(r.x + r.width, r.y, tr, 0, 0),
        nc__vert(r.x + r.width, r.y + r.height, br, 0, 0),
        nc__vert(r.x, r.y + r.height, bl, 0, 0)
    };
    nc__batch_quad(0, corners);
}

void nc_draw_rounded_rectangle(NcRect r, float radius, NcColor color)
{
    if (!nc.ready || !(r.width > 0) || !(r.height > 0))
        return;
    float d = fminf(radius, 0.5f * fminf(r.width, r.height));
    if (!(d > 0))
    {
        nc_draw_rectangle(r.x, r.y, r.width, r.height, color);
        return;
    }
    // Disjoint strips and quarter-disks avoid double blending translucent pixels.
    nc_draw_rectangle(r.x + d, r.y, r.width - 2*d, r.height, color);
    nc_draw_rectangle(r.x, r.y + d, d, r.height - 2*d, color);
    nc_draw_rectangle(r.x + r.width - d, r.y + d, d, r.height - 2*d, color);
    int steps = (int)nc_clamp(ceilf(sqrtf(d) * 1.6f), 3, 64);
    for (int corner = 0; corner < 4; corner++)
    {
        float x = r.x + (corner == 0 || corner == 3 ? r.width - d : d);
        float y = r.y + (corner < 2 ? r.height - d : d);
        float a = (float)NC_PI_INTERNAL * 0.5f * corner;
        NcVec2 prev = { x + d*cosf(a), y + d*sinf(a) };
        for (int i = 1; i <= steps; i++)
        {
            float angle = a + (float)NC_PI_INTERNAL * 0.5f * i / steps;
            NcVec2 point = { x + d*cosf(angle), y + d*sinf(angle) };
            nc_draw_triangle(nc_vec2(x, y), prev, point, color);
            prev = point;
        }
    }
}

void nc_draw_bezier(NcVec2 a, NcVec2 b, NcVec2 c, NcVec2 d, float thickness, NcColor color)
{
    if (!nc.ready || !(thickness > 0))
        return;
    float length = nc_vec2_length(nc_vec2_sub(b, a)) + nc_vec2_length(nc_vec2_sub(c, b)) +
                   nc_vec2_length(nc_vec2_sub(d, c));
    if (!isfinite(length))
        return;
    int steps = (int)nc_clamp(ceilf(length / 6), 4, 256);
    NcVec2 prev = a;
    for (int i = 1; i <= steps; i++)
    {
        float t = (float)i / steps;
        NcVec2 middle = nc_vec2_lerp(b, c, t);
        NcVec2 p = nc_vec2_lerp(nc_vec2_lerp(a, b, t), middle, t);
        NcVec2 q = nc_vec2_lerp(middle, nc_vec2_lerp(c, d, t), t);
        NcVec2 next = nc_vec2_lerp(p, q, t);
        nc_draw_line(prev.x, prev.y, next.x, next.y, thickness, color);
        prev = next;
    }
}

void nc_draw_spline(const NcVec2 *points, int count, float thickness, NcColor color)
{
    if (!nc.ready || !points || count < 2)
        return;
    // Convert consecutive Catmull-Rom spans to cubic Bezier curves.
    for (int i = 0; i < count - 1; i++)
    {
        NcVec2 a = points[i ? i-1 : 0], b = points[i], c = points[i+1];
        NcVec2 d = points[i+2 < count ? i+2 : count-1];
        NcVec2 p = nc_vec2_add(b, nc_vec2_scale(nc_vec2_sub(c, a), 1.0f/6));
        NcVec2 q = nc_vec2_sub(c, nc_vec2_scale(nc_vec2_sub(d, b), 1.0f/6));
        nc_draw_bezier(b, p, q, c, thickness, color);
    }
}

void nc_draw_textured_polygon(NcTexture texture, const NcVec2 *points, const NcVec2 *uv,
                              int count, NcColor tint)
{
    if (!nc.ready || !texture.id || !points || !uv || count < 3)
        return;
    NcVertex2D tri[3];
    tri[0] = nc__vert(points[0].x, points[0].y, tint, uv[0].x, uv[0].y);
    tri[1] = nc__vert(points[1].x, points[1].y, tint, uv[1].x, uv[1].y);
    for (int i = 2; i < count; i++)
    {
        tri[2] = nc__vert(points[i].x, points[i].y, tint, uv[i].x, uv[i].y);
        nc__batch_triangle(texture.id, tri);
        tri[1] = tri[2];
    }
}
