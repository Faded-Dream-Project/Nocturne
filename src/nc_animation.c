/*
    nc_animation.c - borrowed texture atlases and sprite-sheet playback.
    Each animation keeps its own clock and can share frames with other actors.
*/

#include "nc_internal.h"

#include <limits.h>
#include <math.h>

NcAtlas nc_make_atlas(NcTexture texture, const NcAtlasFrame *frames, int count)
{
    if (!texture.id || !frames || count <= 0)
        return (NcAtlas){0};
    return (NcAtlas){ texture, frames, count, 0, 0, 0 };
}

NcAtlas nc_make_sprite_sheet(NcTexture texture, int width, int height)
{
    if (!texture.id || width <= 0 || height <= 0 || texture.width < width || texture.height < height)
        return (NcAtlas){0};
    int columns = texture.width / width, rows = texture.height / height;
    if (rows > INT_MAX / columns)
        return (NcAtlas){0};
    return (NcAtlas){ texture, NULL, columns * rows, columns, width, height };
}

int nc_find_atlas_frame(NcAtlas atlas, const char *name)
{
    if (name && atlas.frames)
        for (int i = 0; i < atlas.count; i++)
            if (atlas.frames[i].name && strcmp(name, atlas.frames[i].name) == 0)
                return i;
    return -1;
}

NcSprite nc_get_atlas_sprite(NcAtlas atlas, int index)
{
    if (index < 0 || index >= atlas.count)
        return (NcSprite){0};
    if (atlas.frames)
        return nc_make_sprite(atlas.texture, atlas.frames[index].source, atlas.frames[index].pivot);
    if (atlas.columns <= 0)
        return (NcSprite){0};
    float w = (float)atlas.tile_width, h = (float)atlas.tile_height;
    NcRect src = { (index % atlas.columns) * w, (index / atlas.columns) * h, w, h };
    return nc_make_sprite(atlas.texture, src, nc_vec2(w * 0.5f, h * 0.5f));
}

NcAnimation nc_make_animation(NcAtlas atlas, int first, int count, float fps, NcPlayback mode)
{
    NcAnimation a = {0};
    if (first < 0 || count <= 0 || first >= atlas.count || count > atlas.count - first ||
        !(fps > 0) || !isfinite(fps) || (unsigned)mode > NC_PLAY_PING_PONG)
        return a;
    a.atlas = atlas;
    a.first = first;
    a.count = count;
    a.frame_duration = 1.0f / fps;
    a.mode = mode;
    nc_restart_animation(&a);
    return a;
}

void nc_restart_animation(NcAnimation *a)
{
    if (!a)
        return;
    a->frame = a->first;
    a->elapsed = 0;
    a->direction = 1;
    a->finished = a->paused = false;
}

void nc_update_animation(NcAnimation *a, float dt)
{
    if (!a || a->paused || a->finished || !(dt > 0) || !isfinite(dt) ||
        a->first < 0 || a->count < 1 || a->first >= a->atlas.count ||
        a->count > a->atlas.count - a->first)
        return;
    int last = a->first + a->count - 1;
    if (a->frame < a->first || a->frame > last || !(a->frame_duration > 0))
        return;
    a->elapsed += dt;
    // Keep unprocessed time on the clock after a long pause. A callback
    // may pause the animation or restart it while entering a frame.
    for (int steps = 0; steps < 4096; steps++)
    {
        const NcAtlasFrame *frames = a->atlas.frames;
        float hold = frames && frames[a->frame].duration > 0
                   ? frames[a->frame].duration : a->frame_duration;
        if (a->elapsed < hold)
            break;
        a->elapsed -= hold;
        if (a->mode == NC_PLAY_ONCE && a->frame == last)
        {
            a->elapsed = 0;
            a->finished = true;
            return;
        }
        if (a->mode == NC_PLAY_PING_PONG && a->count > 1)
        {
            if (a->frame == last)
                a->direction = -1;
            else if (a->frame == a->first)
                a->direction = 1;
            a->frame += a->direction < 0 ? -1 : 1;
        }
        else
            a->frame = a->frame == last ? a->first : a->frame + 1;
        if (frames && frames[a->frame].event && a->on_frame)
        {
            a->on_frame(a->frame, frames[a->frame].event, a->user);
            if (a->paused || a->finished || a->atlas.frames != frames ||
                a->frame < a->first || a->frame > last)
                return;
        }
    }
}

NcSprite nc_get_animation_sprite(NcAnimation animation)
{
    if (animation.count <= 0)
        return (NcSprite){0};
    return nc_get_atlas_sprite(animation.atlas, animation.frame);
}

void nc_draw_sprite_ex(NcSprite sprite, NcVec2 position, NcVec2 scale, float rotation, NcColor tint)
{
    if (!nc.ready || !sprite.texture.id || !sprite.texture.width || !sprite.texture.height ||
        scale.x == 0 || scale.y == 0)
        return;
    NcRect src = sprite.source;
    if (src.width <= 0 || src.height <= 0)
        src = (NcRect){ 0, 0, (float)sprite.texture.width, (float)sprite.texture.height };
    float angle = rotation * ((float)NC_PI_INTERNAL / 180.0f);
    float c = cosf(angle), s = sinf(angle);
    NcVertex2D quad[4];
    for (int i = 0; i < 4; i++)
    {
        float u = (i == 1 || i == 2) ? src.width : 0;
        float v = i >= 2 ? src.height : 0;
        float x = (u - sprite.pivot.x) * scale.x, y = (v - sprite.pivot.y) * scale.y;
        quad[i] = nc__vert(position.x + c*x - s*y, position.y + s*x + c*y, tint,
                           (src.x + u) / sprite.texture.width, (src.y + v) / sprite.texture.height);
    }
    nc__batch_quad(sprite.texture.id, quad);
}

void nc_draw_nine_patch(NcTexture texture, NcNinePatch patch, NcRect dest, NcColor tint)
{
    NcRect src = patch.source;
    if (src.width <= 0 || src.height <= 0)
        src = (NcRect){ 0, 0, (float)texture.width, (float)texture.height };
    if (!nc.ready || !texture.id || dest.width <= 0 || dest.height <= 0 ||
        patch.left < 0 || patch.right < 0 || patch.top < 0 || patch.bottom < 0)
        return;
    float w = patch.left + patch.right, h = patch.top + patch.bottom;
    if (w > src.width || h > src.height)
        return;
    float sx = w > dest.width ? dest.width / w : 1;
    float sy = h > dest.height ? dest.height / h : 1;
    float x[4] = { 0, patch.left, src.width - patch.right, src.width };
    float y[4] = { 0, patch.top, src.height - patch.bottom, src.height };
    float dx[4] = { 0, sx*patch.left, dest.width - sx*patch.right, dest.width };
    float dy[4] = { 0, sy*patch.top, dest.height - sy*patch.bottom, dest.height };
    for (int j = 0; j < 3; j++)
        for (int i = 0; i < 3; i++)
        {
            NcRect from = { src.x+x[i], src.y+y[j], x[i+1]-x[i], y[j+1]-y[j] };
            NcRect to = { dest.x+dx[i], dest.y+dy[j], dx[i+1]-dx[i], dy[j+1]-dy[j] };
            if (from.width > 0 && from.height > 0 && to.width > 0 && to.height > 0)
                nc_draw_texture_pro(texture, from, to, (NcVec2){0}, 0, tint);
        }
}

void nc_draw_texture_tiled(NcTexture texture, NcRect src, NcRect dest,
                           NcVec2 size, NcColor tint)
{
    if (!nc.ready || !texture.id || texture.width <= 0 || texture.height <= 0 ||
        !(size.x > 0 && size.y > 0 && dest.width > 0 && dest.height > 0) ||
        !isfinite(size.x) || !isfinite(size.y))
        return;
    if (src.width <= 0 || src.height <= 0)
        src = (NcRect){ 0, 0, (float)texture.width, (float)texture.height };

    double cols = ceil((double)dest.width / size.x);
    double rows = ceil((double)dest.height / size.y);
    if (cols * rows > 1048576)
        return;
    for (int j = 0; j < (int)rows; j++)
        for (int i = 0; i < (int)cols; i++)
        {
            float x = i * size.x, y = j * size.y;
            float w = fminf(size.x, dest.width - x), h = fminf(size.y, dest.height - y);
            if (w <= 0 || h <= 0)
                continue;
            NcRect from = { src.x, src.y, src.width * (w / size.x), src.height * (h / size.y) };
            NcRect to = { dest.x + x, dest.y + y, w, h };
            nc_draw_texture_pro(texture, from, to, (NcVec2){0}, 0, tint);
        }
}
