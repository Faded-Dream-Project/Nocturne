/* Backend-independent entry points and CPU-side draw helpers. */
#include "nc_internal.h"
#include "nc_gfx.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

// Select a complete driver at link time. No mutable dispatch during a frame.
#ifndef NC_GFX_DRIVER
#define NC_GFX_DRIVER nc__opengl
#endif
extern const NcGfxDriver NC_GFX_DRIVER;

#define NC_CMD(field, name, params, args) void name params { NC_GFX_DRIVER.field args; }
#define NC_QUERY(type, field, name, params, args) type name params { return NC_GFX_DRIVER.field args; }
#include "nc_gfx_api.h"
#undef NC_QUERY
#undef NC_CMD

NcShader nc_load_shader_from_memory(const void *vs, int vs_bytes, const void *fs, int fs_bytes)
{
    if (!nc.ready || (!vs && !fs) || vs_bytes < 0 || fs_bytes < 0 ||
        (vs != NULL) != (vs_bytes > 0) || (fs != NULL) != (fs_bytes > 0))
        return (NcShader){0};

    // The aligned copies also terminate text stages supplied without a trailing NUL.
    char *vertex = vs ? calloc((size_t)vs_bytes + 1, 1) : NULL;
    char *fragment = fs ? calloc((size_t)fs_bytes + 1, 1) : NULL;
    NcShader result = {0};
    if ((!vs || vertex) && (!fs || fragment))
    {
        if (vertex)
            memcpy(vertex, vs, (size_t)vs_bytes);
        if (fragment)
            memcpy(fragment, fs, (size_t)fs_bytes);
#ifdef NC_GPU
        result = nc__gpu_shader(vertex, (size_t)vs_bytes, fragment, (size_t)fs_bytes);
#else
        result = nc_load_shader_from_string(vertex, fragment);
#endif
    }
    free(vertex);
    free(fragment);
    return result;
}

// Model handles carry a resource-table token (index + generation, see
// src/nc_resource.c). The loader families mint the token; unload and the
// scene queries validate it, so a stale or double-unloaded copy of the
// struct is detected instead of dereferenced.
NcModel nc__model_mint_token(NcModel model)
{
    if (model.meshes && !model.token)
    {
        NcResModelOwner *record = malloc(sizeof(*record));
        if (record)
        {
            record->meshes = model.meshes;
            record->scene = model.scene;
            record->mesh_count = model.mesh_count;
            model.token = nc__res_register(NC_RES_TAG_MODEL, record);
        }
    }
    return model;
}

bool nc__model_token_live(const NcModel *model)
{
    if (!model->meshes)
        return false;
    if (!model->token)
        return true; // pre-token handle from an older session (tests build this)
    NcResModelOwner *owner = nc__res_validate(model->token, NC_RES_TAG_MODEL);
    return owner && owner->meshes == model->meshes && owner->scene == model->scene;
}

void nc__model_token_retire(NcModel *model)
{
    if (!model->token)
        return;
    NcResModelOwner *owner = nc__res_release(model->token, NC_RES_TAG_MODEL);
    free(owner);
    model->token = 0;
}

NcModel nc_load_model(const char *path)
{
    NcModel model = {0};
    if (!nc.ready || !path)
        return model;
    const char *ext = strrchr(path, '.');
    if (ext && (!strcmp(ext, ".gltf") || !strcmp(ext, ".glb") ||
                !strcmp(ext, ".GLTF") || !strcmp(ext, ".GLB")))
        return nc__load_gltf(path);
    if (ext && (!strcmp(ext, ".m3d") || !strcmp(ext, ".M3D") || !strcmp(ext, ".a3d")))
        return nc__load_m3d(path);
    if (ext && (!strcmp(ext, ".iqm") || !strcmp(ext, ".IQM")))
        return nc__load_iqm(path);
    model = nc__load_obj_model(path);
    if (!model.mesh_count || model.mesh_textures)
        return model;

    // Same name with .png next to the obj becomes the material, if present.
    char png[1024];
    snprintf(png, sizeof(png), "%s", path);
    size_t len = strlen(png);
    const char *dot = strrchr(png, '.');
    if (dot != NULL && (size_t)(dot - png) + 4 < sizeof(png))
        snprintf((char *)dot, sizeof(png) - (size_t)(dot - png), ".png");
    else if (len + 4 < sizeof(png))
        snprintf(png + len, sizeof(png) - len, ".png");

    FILE *f = fopen(png, "rb");
    if (f != NULL)
    {
        fclose(f);
        model.material = nc_load_texture(png);
    }

    return model;
}

void nc_unload_model(NcModel model)
{
    // A stale handle (already unloaded, or a copy made after unload) refers
    // to freed memory; the token says whether the allocations are live.
    if (model.meshes && !nc__model_token_live(&model))
    {
        nc_log(NC_LOG_WARNING, "nc_unload_model: model was already unloaded");
        return;
    }
    nc__model_token_retire(&model);
    if (model.scene)
        nc__free_gltf(model);
    for (int i = 0; i < model.mesh_count; i++)
    {
        if (model.mesh_textures)
            nc_unload_texture(model.mesh_textures[i]);
        if (model.meshes)
            nc_unload_mesh(model.meshes[i]);
    }
    free(model.mesh_textures);
    free(model.meshes);
    if (model.material.id != 0)
        nc_unload_texture(model.material);
}

void nc_draw_model(NcModel model, NcVec3 position, float scale, NcColor tint)
{
    // A stale handle (already unloaded) would dereference freed meshes;
    // the token check declines instead (same guard as nc_unload_model).
    if (model.meshes && !nc__model_token_live(&model))
    {
        nc_log(NC_LOG_WARNING, "nc_draw_model: model was already unloaded");
        return;
    }
    NcMat4 m = nc_mat4_translate(position.x, position.y, position.z);
    m = nc_mat4_multiply(m, nc_mat4_scale(scale, scale, scale));
    if (model.scene)
        nc__draw_gltf(model, m, tint);
    else if (model.meshes)
        for (int i = 0; i < model.mesh_count; i++)
        {
            NcTexture texture = model.mesh_textures ? model.mesh_textures[i] : model.material;
            nc__draw_mesh(&model.meshes[i], m, texture.id, tint, false);
        }
}

void nc_draw_model_ex(NcModel model, NcVec3 position, NcVec3 rotation_deg,
                      float scale, NcColor tint)
{
    if (model.meshes && !nc__model_token_live(&model))
    {
        nc_log(NC_LOG_WARNING, "nc_draw_model_ex: model was already unloaded");
        return;
    }
    NcMat4 m = nc_mat4_translate(position.x, position.y, position.z);
    m = nc_mat4_multiply(m, nc_mat4_rotate_x(rotation_deg.x));
    m = nc_mat4_multiply(m, nc_mat4_rotate_y(rotation_deg.y));
    m = nc_mat4_multiply(m, nc_mat4_rotate_z(rotation_deg.z));
    m = nc_mat4_multiply(m, nc_mat4_scale(scale, scale, scale));
    if (model.scene)
        nc__draw_gltf(model, m, tint);
    else if (model.meshes)
        for (int i = 0; i < model.mesh_count; i++)
        {
            NcTexture texture = model.mesh_textures ? model.mesh_textures[i] : model.material;
            nc__draw_mesh(&model.meshes[i], m, texture.id, tint, false);
        }
}


NcTexture nc_load_texture(const char *path)
{
    NcTexture tex = {0};
    if (!nc.ready)
    {
        nc_log(NC_LOG_ERROR, "nc_load_texture: no window is open");
        return tex;
    }

    NcImage img = nc_load_image(path);
    if (img.pixels == NULL)
        return tex;

    tex = nc_load_texture_from_image(img);
    nc_unload_image(img);
    return tex;
}

NcTexture nc_load_texture_from_image(NcImage image)
{
    NcTexture tex = {0};
    if (!nc.ready || image.pixels == NULL || image.width <= 0 || image.height <= 0)
        return tex;

    tex.id = nc__upload_texture_rgba(image.pixels, image.width, image.height, NC_FILTER_LINEAR);
    tex.width = image.width;
    tex.height = image.height;
    tex.mipmaps = 1;
    tex.format = NC_PIXELFORMAT_RGBA8;
    tex.token = nc__texture_mint_token(tex);
    return tex;
}

// Texture tokens (resource table, see nc_resource.c): the record mirrors
// id/size so a stale NcTexture copy fails validation.
unsigned int nc__texture_mint_token(NcTexture texture)
{
    NcResTextureOwner *record = malloc(sizeof(*record));
    if (!record)
        return 0;
    record->id = texture.id;
    record->width = texture.width;
    record->height = texture.height;
    return nc__res_register(NC_RES_TAG_TEXTURE, record);
}

bool nc__texture_token_live(const NcTexture *texture)
{
    if (texture->id == 0)
        return false;
    if (!texture->token)
        return true; // engine-internal texture minted without a token
    NcResTextureOwner *owner = nc__res_validate(texture->token, NC_RES_TAG_TEXTURE);
    return owner && owner->id == texture->id;
}

void nc__texture_token_retire(NcTexture *texture)
{
    if (!texture->token)
        return;
    free(nc__res_release(texture->token, NC_RES_TAG_TEXTURE));
    texture->token = 0;
}


NcVertex2D nc__vert(float x, float y, NcColor color, float u, float v)
{
    NcVertex2D out;
    out.x = x;
    out.y = y;
    out.r = color.r / 255.0f;
    out.g = color.g / 255.0f;
    out.b = color.b / 255.0f;
    out.a = color.a / 255.0f;
    out.u = u;
    out.v = v;
    return out;
}


static void nc__draw_tex_quad(NcTexture texture, NcRect src, NcRect dest,
                              NcVec2 pivot, float rotation_deg, NcColor tint)
{
    if (texture.id == 0)
        return;

    if (src.width <= 0.0f || src.height <= 0.0f)
    {
        src.x = 0.0f;
        src.y = 0.0f;
        src.width = (float)texture.width;
        src.height = (float)texture.height;
    }

    float tw = (float)texture.width;
    float th = (float)texture.height;
    float u0 = src.x / tw;
    float v0 = src.y / th;
    float u1 = (src.x + src.width) / tw;
    float v1 = (src.y + src.height) / th;
    if (dest.width < 0.0f)
    {
        float t = u0; u0 = u1; u1 = t; // horizontal flip
    }
    if (dest.height < 0.0f)
    {
        float t = v0; v0 = v1; v1 = t; // vertical flip
    }

    float rad = rotation_deg * ((float)NC_PI_INTERNAL / 180.0f);
    float c = cosf(rad), s = sinf(rad);

    // Rotate each destination corner around the pivot, then translate.
    NcVertex2D v[4];
    const float corners[4][2] = {
        { 0.0f, 0.0f },
        { dest.width, 0.0f },
        { dest.width, dest.height },
        { 0.0f, dest.height },
    };
    const float uvs[4][2] = {
        { u0, v0 }, { u1, v0 }, { u1, v1 }, { u0, v1 },
    };
    for (int i = 0; i < 4; i++)
    {
        float lx = corners[i][0] - pivot.x;
        float ly = corners[i][1] - pivot.y;
        v[i] = nc__vert(dest.x + pivot.x + lx * c - ly * s,
                        dest.y + pivot.y + lx * s + ly * c,
                        tint, uvs[i][0], uvs[i][1]);
    }
    nc__batch_quad(texture.id, v);
}


void nc_draw_texture(NcTexture texture, float x, float y, NcColor tint)
{
    NcRect src = { 0.0f, 0.0f, 0.0f, 0.0f };
    NcRect dest = { x, y, (float)texture.width, (float)texture.height };
    NcVec2 pivot = { 0.0f, 0.0f };
    nc__draw_tex_quad(texture, src, dest, pivot, 0.0f, tint);
}

void nc_draw_texture_rec(NcTexture texture, NcRect source, float x, float y, NcColor tint)
{
    NcRect dest;
    if (source.width <= 0.0f || source.height <= 0.0f)
    {
        // Whole texture at its natural size.
        dest.x = x;
        dest.y = y;
        dest.width = (float)texture.width;
        dest.height = (float)texture.height;
    }
    else
    {
        dest.x = x;
        dest.y = y;
        dest.width = source.width;
        dest.height = source.height;
    }
    NcVec2 pivot = { 0.0f, 0.0f };
    nc__draw_tex_quad(texture, source, dest, pivot, 0.0f, tint);
}

void nc_draw_texture_pro(NcTexture texture, NcRect source, NcRect dest,
                         NcVec2 pivot, float rotation_deg, NcColor tint)
{
    nc__draw_tex_quad(texture, source, dest, pivot, rotation_deg, tint);
}

NcSprite nc_make_sprite(NcTexture texture, NcRect source, NcVec2 pivot)
{
    NcSprite sprite;
    sprite.texture = texture;
    sprite.source = source;
    sprite.pivot = pivot;
    return sprite;
}

NcSprite nc_load_sprite(const char *path)
{
    NcSprite sprite;
    sprite.texture = nc_load_texture(path);
    sprite.source.x = 0.0f;
    sprite.source.y = 0.0f;
    sprite.source.width = (float)sprite.texture.width;
    sprite.source.height = (float)sprite.texture.height;
    sprite.pivot.x = sprite.source.width * 0.5f;
    sprite.pivot.y = sprite.source.height * 0.5f;
    return sprite;
}

void nc_draw_sprite(NcSprite sprite, float x, float y,
                    float rotation_deg, float scale, NcColor tint)
{
    if (sprite.texture.id == 0)
        return;
    if (scale == 0.0f)
        scale = 1.0f;

    // A zeroed source means "the whole texture"; resolve it first so the
    // destination size is correct.
    NcRect src = sprite.source;
    if (src.width <= 0.0f || src.height <= 0.0f)
    {
        src.x = 0.0f;
        src.y = 0.0f;
        src.width = (float)sprite.texture.width;
        src.height = (float)sprite.texture.height;
    }

    NcRect dest;
    dest.x = x - sprite.pivot.x * scale;
    dest.y = y - sprite.pivot.y * scale;
    dest.width = src.width * scale;
    dest.height = src.height * scale;

    NcVec2 pivot = { sprite.pivot.x * scale, sprite.pivot.y * scale };
    nc__draw_tex_quad(sprite.texture, src, dest, pivot, rotation_deg, tint);
}

void nc_draw_mesh(NcMesh mesh, NcMat4 transform, NcTexture texture, NcColor tint)
{
    if (mesh.ibo && mesh.index_count > 0)
    {
        if (!nc__mesh_token_live(&mesh))
        {
            nc_log(NC_LOG_WARNING, "nc_draw_mesh: mesh was already unloaded");
            return;
        }
        nc__draw_mesh(&mesh, transform, texture.id, tint, false);
    }
}

NcLight nc_make_directional_light(NcVec3 direction, NcColor color)
{
    NcLight light;
    memset(&light, 0, sizeof(light));
    light.enabled = true;
    light.type = NC_LIGHT_DIRECTIONAL;
    light.direction = direction;
    light.color = color;
    return light;
}

NcLight nc_make_point_light(NcVec3 position, NcColor color, float range)
{
    NcLight light;
    memset(&light, 0, sizeof(light));
    light.enabled = true;
    light.type = NC_LIGHT_POINT;
    light.position = position;
    light.color = color;
    light.range = range;
    return light;
}

NcLight nc_make_spot_light(NcVec3 position, NcVec3 direction, NcColor color,
                           float angle, float range)
{
    NcLight light;
    memset(&light, 0, sizeof(light));
    light.enabled = true;
    light.type = NC_LIGHT_SPOT;
    light.position = position;
    light.direction = direction;
    light.color = color;
    light.angle = angle;
    light.range = range;
    return light;
}

NcVec2 nc_screen_to_world2d(NcCamera2D camera, NcVec2 screen)
{
    if (!isfinite(camera.zoom) || camera.zoom == 0)
        return camera.target;
    // Inverse of the transform nc_begin_mode2d sets up.
    NcVec2 d = { (screen.x - camera.offset.x) / camera.zoom,
                 (screen.y - camera.offset.y) / camera.zoom };

    float rad = camera.rotation * ((float)NC_PI_INTERNAL / 180.0f);
    float c = cosf(rad), s = sinf(rad);

    NcVec2 world;
    world.x = camera.target.x + d.x * c - d.y * s;
    world.y = camera.target.y + d.x * s + d.y * c;
    return world;
}

// Use the same camera-depth intervals for atlas recording and sampling on
// every backend. Near tiles follow the view; the last covers the full scene.
void nc__shadow_cascades(NcVec3 direction, NcVec3 center, float extent, const NcCamera3D *camera,
                         int splits, NcMat4 views[4], float ends[4])
{
    NcVec3 dir = nc_vec3_normalize(direction);
    NcVec3 up = fabsf(dir.y) > 0.99f ? nc_vec3(0, 0, 1) : nc_vec3(0, 1, 0);
    NcVec3 forward = nc_vec3_normalize(nc_vec3_sub(camera->target, camera->position));
    float distance = nc_vec3_length(nc_vec3_sub(camera->position, center));
    float far_z = fmaxf(distance + extent, 1);
    float near_z = 0;
    for (int i = 0; i < splits; ++i)
    {
        float end = far_z * powf((float)(i + 1) / splits, 1.5f);
        float radius = fminf(extent, fmaxf(0.25f, end));
        NcVec3 focus = i == splits - 1 ? center :
            nc_vec3_add(camera->position, nc_vec3_scale(forward, (near_z + end) * 0.5f));
        NcVec3 eye = nc_vec3_sub(focus, nc_vec3_scale(dir, radius * 2));
        NcMat4 view = nc_mat4_look_at(eye, focus, up);
        NcMat4 proj = nc_mat4_ortho(-radius, radius, -radius, radius, 0.1f, radius * 4);
        views[i] = nc_mat4_multiply(proj, view);
        ends[i] = end;
        near_z = end;
    }
}

NcMat4 nc__projection3d(NcCamera3D camera, float aspect)
{
    NcMat4 proj;
    if (camera.projection == NC_CAMERA_ORTHOGRAPHIC)
    {
        float dist = nc_vec3_length(nc_vec3_sub(camera.position, camera.target));
        if (dist < 0.0001f)
            dist = 1.0f;
        proj = nc_mat4_ortho(-dist * aspect, dist * aspect, -dist, dist, 0.1f, 1000.0f);
    }
    else
    {
        if (camera.fov_y <= 0.0f)
            camera.fov_y = 60.0f;
        proj = nc_mat4_perspective(camera.fov_y, aspect, 0.1f, 1000.0f);
    }
    return proj;
}

NcVec2 nc_world_to_screen3d(NcCamera3D camera, NcVec3 world)
{
    NcVec2 out = { -1.0f, -1.0f };
    if (!nc.ready)
        return out;

    int target_w = nc.window_width;
    int target_h = nc.window_height;
    if (nc__texture_mode_active())
        nc__target_size(&target_w, &target_h);
    float aspect = (target_h > 0) ? (float)target_w / (float)target_h : 1.0f;
    NcMat4 proj = nc__projection3d(camera, aspect);
    NcMat4 view = nc_mat4_look_at(camera.position, camera.target, camera.up);
    NcMat4 viewproj = nc_mat4_multiply(proj, view);
    // Projection and screen conversion cancel the render target's Y flip.

    // Project with an explicit w division.
    float x = viewproj.m[0] * world.x + viewproj.m[4] * world.y + viewproj.m[8] * world.z + viewproj.m[12];
    float y = viewproj.m[1] * world.x + viewproj.m[5] * world.y + viewproj.m[9] * world.z + viewproj.m[13];
    float w = viewproj.m[3] * world.x + viewproj.m[7] * world.y + viewproj.m[11] * world.z + viewproj.m[15];
    if (w <= 0.0f)
        return out;

    out.x = (x / w * 0.5f + 0.5f) * (float)target_w;
    out.y = (0.5f - y / w * 0.5f) * (float)target_h;
    return out;
}
