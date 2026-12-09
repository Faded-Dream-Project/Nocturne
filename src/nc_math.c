/*
    nc_math.c - small vector / color helpers
*/

#include "nc_internal.h"

#include <math.h>

//----------------------------------------------------------------------------------
// NcVec2
//----------------------------------------------------------------------------------

NcVec2 nc_vec2(float x, float y)
{
    NcVec2 v = { x, y };
    return v;
}

NcVec2 nc_vec2_add(NcVec2 a, NcVec2 b)
{
    return nc_vec2(a.x + b.x, a.y + b.y);
}

NcVec2 nc_vec2_sub(NcVec2 a, NcVec2 b)
{
    return nc_vec2(a.x - b.x, a.y - b.y);
}

NcVec2 nc_vec2_scale(NcVec2 v, float s)
{
    return nc_vec2(v.x * s, v.y * s);
}

float nc_vec2_dot(NcVec2 a, NcVec2 b)
{
    return a.x * b.x + a.y * b.y;
}

float nc_vec2_length(NcVec2 v)
{
    return sqrtf(v.x * v.x + v.y * v.y);
}

NcVec2 nc_vec2_normalize(NcVec2 v)
{
    float len = nc_vec2_length(v);
    if (len > 0.0000001f)
        return nc_vec2_scale(v, 1.0f / len);
    return nc_vec2(0.0f, 0.0f);
}

NcVec2 nc_vec2_lerp(NcVec2 a, NcVec2 b, float t)
{
    return nc_vec2(a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t);
}

//----------------------------------------------------------------------------------
// NcVec3
//----------------------------------------------------------------------------------

NcVec3 nc_vec3(float x, float y, float z)
{
    NcVec3 v = { x, y, z };
    return v;
}

NcVec3 nc_vec3_add(NcVec3 a, NcVec3 b)
{
    return nc_vec3(a.x + b.x, a.y + b.y, a.z + b.z);
}

NcVec3 nc_vec3_sub(NcVec3 a, NcVec3 b)
{
    return nc_vec3(a.x - b.x, a.y - b.y, a.z - b.z);
}

NcVec3 nc_vec3_scale(NcVec3 v, float s)
{
    return nc_vec3(v.x * s, v.y * s, v.z * s);
}

float nc_vec3_dot(NcVec3 a, NcVec3 b)
{
    return a.x * b.x + a.y * b.y + a.z * b.z;
}

NcVec3 nc_vec3_cross(NcVec3 a, NcVec3 b)
{
    return nc_vec3(a.y * b.z - a.z * b.y,
                   a.z * b.x - a.x * b.z,
                   a.x * b.y - a.y * b.x);
}

float nc_vec3_length(NcVec3 v)
{
    return sqrtf(v.x * v.x + v.y * v.y + v.z * v.z);
}

NcVec3 nc_vec3_normalize(NcVec3 v)
{
    float len = nc_vec3_length(v);
    if (len > 0.0000001f)
        return nc_vec3_scale(v, 1.0f / len);
    return nc_vec3(0.0f, 0.0f, 0.0f);
}

NcVec3 nc_vec3_lerp(NcVec3 a, NcVec3 b, float t)
{
    return nc_vec3(a.x + (b.x - a.x) * t,
                   a.y + (b.y - a.y) * t,
                   a.z + (b.z - a.z) * t);
}

//----------------------------------------------------------------------------------
// NcVec4 / colors
//----------------------------------------------------------------------------------

NcVec4 nc_vec4(float x, float y, float z, float w)
{
    NcVec4 v = { x, y, z, w };
    return v;
}

NcVec4 nc_vec4_lerp(NcVec4 a, NcVec4 b, float t)
{
    return nc_vec4(a.x + (b.x - a.x) * t,
                   a.y + (b.y - a.y) * t,
                   a.z + (b.z - a.z) * t,
                   a.w + (b.w - a.w) * t);
}

NcColor nc_fade(NcColor color, float t)
{
    if (t < 0.0f)
        t = 0.0f;
    if (t > 1.0f)
        t = 1.0f;
    color.a = (uint8_t)(color.a * t + 0.5f);
    return color;
}

float nc_clamp(float value, float low, float high)
{
    if (value < low)
        return low;
    if (value > high)
        return high;
    return value;
}

float nc_lerp(float a, float b, float t)
{
    return a + (b - a) * t;
}

//----------------------------------------------------------------------------------
// NcMat4 (column-major: m[col*4 + row])
//----------------------------------------------------------------------------------

#include <string.h> // memset/memcpy

#define NC_PI NC_PI_INTERNAL // from nc_internal.h

static float nc__deg2rad(float degrees)
{
    return degrees * (float)NC_PI / 180.0f;
}

NcMat4 nc_mat4_identity(void)
{
    NcMat4 m;
    memset(&m, 0, sizeof(m));
    m.m[0] = 1.0f;
    m.m[5] = 1.0f;
    m.m[10] = 1.0f;
    m.m[15] = 1.0f;
    return m;
}

NcMat4 nc_mat4_multiply(NcMat4 a, NcMat4 b)
{
    NcMat4 out;
    for (int col = 0; col < 4; col++)
    {
        for (int row = 0; row < 4; row++)
        {
            out.m[col * 4 + row] =
                a.m[0 * 4 + row] * b.m[col * 4 + 0] +
                a.m[1 * 4 + row] * b.m[col * 4 + 1] +
                a.m[2 * 4 + row] * b.m[col * 4 + 2] +
                a.m[3 * 4 + row] * b.m[col * 4 + 3];
        }
    }
    return out;
}

NcMat4 nc_mat4_translate(float x, float y, float z)
{
    NcMat4 m = nc_mat4_identity();
    m.m[12] = x;
    m.m[13] = y;
    m.m[14] = z;
    return m;
}

NcMat4 nc_mat4_scale(float x, float y, float z)
{
    NcMat4 m = nc_mat4_identity();
    m.m[0] = x;
    m.m[5] = y;
    m.m[10] = z;
    return m;
}

NcMat4 nc_mat4_rotate_x(float degrees)
{
    float rad = nc__deg2rad(degrees);
    float c = cosf(rad), s = sinf(rad);
    NcMat4 m = nc_mat4_identity();
    m.m[5] = c;  m.m[9]  = -s;
    m.m[6] = s;  m.m[10] =  c;
    return m;
}

NcMat4 nc_mat4_rotate_y(float degrees)
{
    float rad = nc__deg2rad(degrees);
    float c = cosf(rad), s = sinf(rad);
    NcMat4 m = nc_mat4_identity();
    m.m[0] =  c;  m.m[8]  = s;
    m.m[2] = -s;  m.m[10] = c;
    return m;
}

NcMat4 nc_mat4_rotate_z(float degrees)
{
    float rad = nc__deg2rad(degrees);
    float c = cosf(rad), s = sinf(rad);
    NcMat4 m = nc_mat4_identity();
    m.m[0] = c;  m.m[4] = -s;
    m.m[1] = s;  m.m[5] =  c;
    return m;
}

NcMat4 nc_mat4_ortho(float left, float right, float bottom, float top, float near_z, float far_z)
{
    NcMat4 m = nc_mat4_identity();
    m.m[0] = 2.0f / (right - left);
    m.m[5] = 2.0f / (top - bottom);
    m.m[10] = -2.0f / (far_z - near_z);
    m.m[12] = -(right + left) / (right - left);
    m.m[13] = -(top + bottom) / (top - bottom);
    m.m[14] = -(far_z + near_z) / (far_z - near_z);
    return m;
}

NcMat4 nc_mat4_perspective(float fov_y_degrees, float aspect, float near_z, float far_z)
{
    float tan_half = tanf(nc__deg2rad(fov_y_degrees) * 0.5f);
    NcMat4 m;
    memset(&m, 0, sizeof(m));
    m.m[0] = 1.0f / (aspect * tan_half);
    m.m[5] = 1.0f / tan_half;
    m.m[10] = -(far_z + near_z) / (far_z - near_z);
    m.m[11] = -1.0f;
    m.m[14] = -(2.0f * far_z * near_z) / (far_z - near_z);
    return m;
}

NcMat4 nc_mat4_look_at(NcVec3 eye, NcVec3 target, NcVec3 up)
{
    NcVec3 f = nc_vec3_normalize(nc_vec3_sub(target, eye)); // forward
    NcVec3 r = nc_vec3_normalize(nc_vec3_cross(f, up));   // right
    NcVec3 u = nc_vec3_cross(r, f);                        // true up

    NcMat4 m = nc_mat4_identity();
    m.m[0] = r.x;  m.m[4] = r.y;  m.m[8]  = r.z;
    m.m[1] = u.x;  m.m[5] = u.y;  m.m[9]  = u.z;
    m.m[2] = -f.x; m.m[6] = -f.y; m.m[10] = -f.z;
    m.m[12] = -nc_vec3_dot(r, eye);
    m.m[13] = -nc_vec3_dot(u, eye);
    m.m[14] = nc_vec3_dot(f, eye);
    return m;
}

NcVec3 nc_vec3_transform(NcMat4 m, NcVec3 v)
{
    NcVec3 out;
    out.x = m.m[0] * v.x + m.m[4] * v.y + m.m[8] * v.z + m.m[12];
    out.y = m.m[1] * v.x + m.m[5] * v.y + m.m[9] * v.z + m.m[13];
    out.z = m.m[2] * v.x + m.m[6] * v.y + m.m[10] * v.z + m.m[14];
    return out;
}
