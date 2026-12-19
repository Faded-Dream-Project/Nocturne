/* Camera helpers in logical screen coordinates. */
#include "nc_internal.h"

#include <math.h>

NcVec2 nc_world_to_screen2d(NcCamera2D camera, NcVec2 world)
{
    NcVec2 d = nc_vec2_scale(nc_vec2_sub(world, camera.target), camera.zoom);
    float rad = camera.rotation * ((float)NC_PI_INTERNAL / 180.0f);
    float c = cosf(rad), s = sinf(rad);
    return nc_vec2(camera.offset.x + c*d.x + s*d.y, camera.offset.y - s*d.x + c*d.y);
}

void nc_camera2d_follow(NcCamera2D *camera, NcVec2 target, float half_life, float dt)
{
    if (!camera || !(dt > 0) || !isfinite(dt) || !isfinite(half_life) || half_life < 0)
        return;
    float t = half_life == 0 ? 1 : 1 - exp2f(-dt / half_life);
    camera->target = nc_vec2_lerp(camera->target, target, t);
}

void nc_camera2d_constrain(NcCamera2D *camera, NcRect bounds, NcVec2 size)
{
    if (!camera || !isfinite(camera->zoom) || camera->zoom == 0 ||
        !(bounds.width > 0 && bounds.height > 0 && size.x > 0 && size.y > 0))
        return;

    // Constrain the world-space center of the rotated view, allowing an
    // off-center camera pivot and negative zoom.
    float rad = camera->rotation * ((float)NC_PI_INTERNAL / 180.0f);
    float c = fabsf(cosf(rad)), s = fabsf(sinf(rad));
    float scale = 0.5f / fabsf(camera->zoom);
    float dx = fmaxf(0, bounds.width/2 - (c*size.x + s*size.y)*scale);
    float dy = fmaxf(0, bounds.height/2 - (s*size.x + c*size.y)*scale);
    float x = bounds.x + bounds.width/2, y = bounds.y + bounds.height/2;
    NcVec2 center = nc_screen_to_world2d(*camera, nc_vec2_scale(size, 0.5f));
    camera->target.x += nc_clamp(center.x, x-dx, x+dx) - center.x;
    camera->target.y += nc_clamp(center.y, y-dy, y+dy) - center.y;
}

NcCameraShake nc_make_camera_shake(float pixels, float seconds, uint32_t seed)
{
    if (!(pixels > 0) || !(seconds > 0) || !isfinite(pixels) || !isfinite(seconds))
        return (NcCameraShake){0};
    return (NcCameraShake){ pixels, seconds, seconds, seed };
}

NcVec2 nc_update_camera_shake(NcCameraShake *shake, float dt)
{
    if (!shake || !(shake->duration > 0) || !(shake->remaining > 0) || dt < 0 || !isfinite(dt))
        return (NcVec2){0};
    shake->remaining = fmaxf(0, shake->remaining - dt);
    float t = shake->remaining / shake->duration;
    float phase = (shake->seed & 65535u) * (2*(float)NC_PI_INTERNAL / 65536);
    float age = shake->duration - shake->remaining;
    float strength = shake->amplitude * t*t;
    return nc_vec2(strength*sinf(phase + 113*age), strength*cosf(phase + 157*age));
}

void nc_begin_view2d(NcCamera2D camera, int x, int y, int width, int height)
{
    if (!nc.ready || nc__mode3d_active())
        return;
    nc_begin_scissor(x, y, width > 0 ? width : 0, height > 0 ? height : 0);
    camera.offset.x += x;
    camera.offset.y += y;
    nc_begin_mode2d(camera);
}

void nc_end_view2d(void)
{
    if (!nc.ready || nc__mode3d_active())
        return;
    nc_end_mode2d();
    nc_end_scissor();
}
