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
