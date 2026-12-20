// Shared native renderer. The platform supplies the device and presentation
// surface. A sampleable color target keeps window and offscreen passes alike.
#include "device.h"
#include "nc_gfx.h"
#include "draw.glsl.h"
#include <math.h>
#include <stdlib.h>
#include <limits.h>
#include <string.h>
#include <stdio.h>

enum
{
    TEXTURES = 2048,

    PIPELINES = 256,
    BATCH = 6144,
    INSTANCES = 1024
};
typedef struct
{
    sg_image image, depth, msaa;
    unsigned depth_id;
    bool owned_depth;
    sg_view view;
    sg_attachments attachments;
    sg_sampler_desc sampling;
    sg_sampler sampler;
    int width, height, samples, mips;
    bool initialized, cube;
} Texture;
typedef struct
{
    sg_shader handle;
    lighting_t values;
#ifdef NC_SHADERC
    int slots;
    char names[21][64];
#endif
    unsigned cube;
    char vertex[1024], fragment[1024];
} Program;
typedef struct
{
    unsigned program;
    sg_blend_state blend;
    sg_stencil_state stencil;
    sg_cull_mode cull;
    bool test, write, indexed, skin, screen, sky, lines;
    int samples;
} Pipeline;
typedef struct
{
    NcMesh cube, sphere, cylinder, plane;
    NcVec3 billboard_right, billboard_up;
    bool active;
} Primitives;
static Primitives renderer3d;
// Keep triangle indices until a mesh first needs its diagnostic line list.
typedef struct EdgeList
{
    struct EdgeList *next;
    unsigned source;
    size_t count;
    unsigned *triangles;
    sg_buffer lines;
} EdgeList;
static struct
{
    EdgeList *edges;
    Program programs[64];
    unsigned white_cube;
    sg_shader draw, skinned, sky;
    Texture textures[TEXTURES];
    unsigned white, window, target, texture, skin, effect;
    sg_buffer *streams;
    int stream_capacity;
    sg_buffer identity;
    int used;
    Pipeline state, keys[PIPELINES];
    sg_pipeline pipelines[PIPELINES];
    int count;
    bool pass, clip, skip, wire;
    int scissor[4];
    NcMat4 projection, base, view;
    lighting_t lights;
    // PBR/IBL state (see native_set_material / native_set_ibl).
    float material_metallic, material_roughness, material_specular;
    NcMaterialMaps maps;
    NcCubemap ibl;
    float ibl_strength;
    // Directional shadow pass (begin/end_shadow_pass): a depth-only
    // attachment rendered with the shadow program, then sampled on view 2.
    sg_shader shadow_shader[2];
    sg_pipeline shadow_pipeline[2];
    Texture *shadow_target;
    NcMat4 light_view[4];
    int shadow_source, splits, slice;
    float cascade_ends[4];
    float shadow_strength;
    bool in_shadow;
    bones_t bones;
    NcRenderStats stats;
    NcVertex3D vertices[BATCH];
    int vertex_count;
    NcMat4 transforms[INSTANCES];
    NcMesh mesh;
    NcColor tint;
    int instances;
    bool unlit;
} gpu;

static void native_flush_batch(void);
static sg_buffer stream(const void *data, size_t bytes, bool staging);
static int light_cull(lighting_t *out);
static void finish_pass(void)
{
    native_flush_batch();
    if (gpu.pass && !gpu.in_shadow)
        sg_end_pass();
    gpu.pass = false; // the shadow pass owns its own end (end_shadow_pass)
}
static Texture *lookup(unsigned id)
{
    return id && id < TEXTURES && gpu.textures[id].image.id ? &gpu.textures[id] : NULL;
}
static void release_texture(unsigned id)
{
    Texture *t = lookup(id);
    if (!t)
        return;
    finish_pass();
    sg_destroy_sampler(t->sampler);
    sg_destroy_view(t->view);
    sg_destroy_view(t->attachments.colors[0]);
    sg_destroy_view(t->attachments.resolves[0]);
    sg_destroy_view(t->attachments.depth_stencil);
    sg_destroy_image(t->msaa);
    if (t->depth_id)
        release_texture(t->depth_id);
    else
        sg_destroy_image(t->depth);
    sg_destroy_image(t->image);
    *t = (Texture){0};
}
static void sample_texture(Texture *t)
{
    native_flush_batch();
    sg_destroy_sampler(t->sampler);
    t->sampler = sg_make_sampler(&t->sampling);
}
static unsigned create_texture(sg_image_desc desc, NcTextureFilter filter)
{
    unsigned id = 1;
    while (id < TEXTURES && lookup(id))
        id++;
    if (id == TEXTURES || !sg_isvalid() || desc.width < 1 || desc.height < 1)
        return 0;
    Texture *t = &gpu.textures[id];
    t->image = sg_make_image(&desc);
    t->width = desc.width;
    t->height = desc.height;
    t->cube = desc.type == SG_IMAGETYPE_CUBE;
    t->mips = desc.num_mipmaps ? desc.num_mipmaps : 1;
    if (sg_query_image_state(t->image) == SG_RESOURCESTATE_VALID)
    {
        t->view = sg_make_view(&(sg_view_desc){.texture.image = t->image});
        t->sampling.wrap_u = t->sampling.wrap_v = t->sampling.wrap_w = SG_WRAP_CLAMP_TO_EDGE;
        t->sampling.min_filter = t->sampling.mag_filter =
            filter == NC_FILTER_POINT ? SG_FILTER_NEAREST : SG_FILTER_LINEAR;
        t->sampling.max_lod = 0.001f;
        sample_texture(t);
        if (sg_query_view_state(t->view) == SG_RESOURCESTATE_VALID &&
            sg_query_sampler_state(t->sampler) == SG_RESOURCESTATE_VALID)
            return id;
    }
    release_texture(id);
    return 0;
}
static unsigned native_upload_texture_rgba(const void *pixels, int w, int h, NcTextureFilter filter)
{
    if (!pixels || w < 1 || h < 1 || w > 16384 || h > 16384)
        return 0;
    // Keep the complete immutable mip chain on the GPU. Sampling starts at level zero.
    int levels = 1;
    size_t size = 0;
    for (int x = w, y = h;; x = x > 1 ? x / 2 : 1, y = y > 1 ? y / 2 : 1)
    {
        size += (size_t)x * y * 4;
        if (x == 1 && y == 1)
            break;
        levels++;
    }
    unsigned char *data = malloc(size);
    if (!data)
        return 0;
    memcpy(data, pixels, (size_t)w * h * 4);
    unsigned char *src = data;
    for (int x = w, y = h; x > 1 || y > 1;)
    {
        int nx = x > 1 ? x / 2 : 1, ny = y > 1 ? y / 2 : 1;
        unsigned char *dst = src + (size_t)x * y * 4;
        for (int j = 0; j < ny; j++)
            for (int i = 0; i < nx; i++)
                for (int c = 0; c < 4; c++)
                {
                    unsigned char *a = src + 4 * (2 * j * x + 2 * i) + c;
                    int dx = x > 1 ? 4 : 0, dy = y > 1 ? 4 * x : 0;
                    dst[4 * (j * nx + i) + c] = (unsigned char)((a[0] + a[dx] + a[dy] + a[dx + dy] + 2) / 4);
                }
        src = dst;
        x = nx;
        y = ny;
    }
    unsigned id = create_texture((sg_image_desc){.width = w,
                                                 .height = h,
                                                 .num_mipmaps = levels,
                                                 .pixel_format = SG_PIXELFORMAT_RGBA8,
                                                 .data = {data, size}},
                                 filter);
    free(data);
    return id;
}
static void native_unload_texture(NcTexture tex)
{
    Texture *t = lookup(tex.id);
    if (t && !t->samples && !t->owned_depth)
        release_texture(tex.id);
}
static void native_set_texture_filter(NcTexture tex, NcTextureFilter filter)
{
    Texture *t = lookup(tex.id);
    if (!t)
        return;
    t->sampling.min_filter = t->sampling.mag_filter =
        filter == NC_FILTER_POINT ? SG_FILTER_NEAREST : SG_FILTER_LINEAR;
    t->sampling.mipmap_filter = filter == NC_FILTER_TRILINEAR ? SG_FILTER_LINEAR : SG_FILTER_NEAREST;
    if (filter == NC_FILTER_POINT)
        t->sampling.max_anisotropy = 1;
    if (t->sampling.max_anisotropy > 1)
        t->sampling.mipmap_filter = SG_FILTER_LINEAR;
    sample_texture(t);
}
static sg_wrap wrap(int mode)
{
    return mode == 10497 ? SG_WRAP_REPEAT : mode == 33648 ? SG_WRAP_MIRRORED_REPEAT : SG_WRAP_CLAMP_TO_EDGE;
}
static void native_set_texture_wrap(NcTexture tex, NcTextureWrap mode)
{
    Texture *t = lookup(tex.id);
    if (!t)
        return;
    if ((unsigned)mode > NC_WRAP_MIRROR)
        return;
    t->sampling.wrap_u = t->sampling.wrap_v = mode == NC_WRAP_REPEAT   ? SG_WRAP_REPEAT
                                              : mode == NC_WRAP_MIRROR ? SG_WRAP_MIRRORED_REPEAT
                                                                       : SG_WRAP_CLAMP_TO_EDGE;
    sample_texture(t);
}
static void native_sampler(NcTexture tex, int s, int v, int min, int mag)
{
    Texture *t = lookup(tex.id);
    if (!t)
        return;
    t->sampling.wrap_u = wrap(s);
    t->sampling.wrap_v = wrap(v);
    t->sampling.min_filter = min == 9728 || min == 9984 || min == 9986 ? SG_FILTER_NEAREST : SG_FILTER_LINEAR;
    t->sampling.mag_filter = mag == 9728 ? SG_FILTER_NEAREST : SG_FILTER_LINEAR;
    t->sampling.mipmap_filter = min >= 9986 ? SG_FILTER_LINEAR : SG_FILTER_NEAREST;
    if (min >= 9984)
        t->sampling.max_lod = (float)t->mips;
    sample_texture(t);
}
static bool native_generate_texture_mipmaps(NcTexture *tex)
{
    Texture *t = tex ? lookup(tex->id) : NULL;
    if (!t || t->samples || t->cube || (t->mips == 1 && (t->width > 1 || t->height > 1)))
        return false;
    tex->mipmaps = t->mips;
    t->sampling.max_lod = (float)t->mips;
    sample_texture(t);
    return true;
}
static int native_set_texture_anisotropy(NcTexture tex, int level)
{
    Texture *t = lookup(tex.id);
    if (!t)
        return 0;
    level = level > 16 ? 16 : level < 1 ? 1 : level;
    t->sampling.max_anisotropy = level;
    if (level > 1)
        t->sampling.min_filter = t->sampling.mag_filter = t->sampling.mipmap_filter = SG_FILTER_LINEAR;
    sample_texture(t);
    return level;
}
static const sg_pixel_format formats[] = {SG_PIXELFORMAT_RGBA8,      SG_PIXELFORMAT_BC1_RGBA,
                                          SG_PIXELFORMAT_BC3_RGBA,   SG_PIXELFORMAT_ETC2_RGB8,
                                          SG_PIXELFORMAT_ETC2_RGBA8, SG_PIXELFORMAT_ASTC_4x4_RGBA};
static bool native_is_texture_format_supported(NcPixelFormat format)
{
    return sg_isvalid() && (unsigned)format < sizeof(formats) / sizeof(*formats) &&
           sg_query_pixelformat(formats[format]).sample;
}
static NcTexture native_load_compressed_texture(const void *data, int bytes, int w, int h,
                                                NcPixelFormat format)
{
    if (!data || w <= 0 || h <= 0 || w > 16384 || h > 16384 || !format ||
        !native_is_texture_format_supported(format) ||
        sg_query_surface_pitch(formats[format], w, h, 1) != bytes)
        return (NcTexture){0};
    unsigned id = create_texture(
        (sg_image_desc){
            .width = w, .height = h, .pixel_format = formats[format], .data = {data, (size_t)bytes}},
        NC_FILTER_LINEAR);
    return (NcTexture){id, w, h, 1, format, 0};
}
static NcCubemap native_load_cubemap(const NcImage faces[6])
{
    if (!faces || faces[0].width < 1 || faces[0].width > 8192)
        return (NcCubemap){0};
    int n = faces[0].width;
    size_t bytes = (size_t)n * n * 4;
    for (int i = 0; i < 6; i++)
        if (faces[i].width != n || faces[i].height != n || !faces[i].pixels || faces[i].channels != 4)
            return (NcCubemap){0};
    unsigned char *pixels = malloc(bytes * 6);
    if (!pixels)
        return (NcCubemap){0};
    for (int i = 0; i < 6; i++)
        memcpy(pixels + bytes * i, faces[i].pixels, bytes);
    unsigned id = create_texture((sg_image_desc){.width = n,
                                                 .height = n,
                                                 .type = SG_IMAGETYPE_CUBE,
                                                 .pixel_format = SG_PIXELFORMAT_RGBA8,
                                                 .data = {pixels, bytes * 6}},
                                 NC_FILTER_LINEAR);
    free(pixels);
    return (NcCubemap){id, n};
}
static void native_unload_cubemap(NcCubemap cube)
{
    release_texture(cube.id);
}

static NcRenderTexture native_load_render_texture_msaa(int w, int h, int samples)
{
    if (w < 1 || h < 1 || samples < 1 || w > 16384 || h > 16384 || !sg_isvalid())
        return (NcRenderTexture){0};
    samples = samples >= 4 && sg_query_pixelformat(SG_PIXELFORMAT_RGBA8).msaa ? 4 : 1;
    sg_image_desc desc = {.width = w,
                          .height = h,
                          .pixel_format = SG_PIXELFORMAT_RGBA8,
                          .usage.copy_src = true,
                          .usage.color_attachment = samples == 1,
                          .usage.resolve_attachment = samples > 1};
    unsigned id = create_texture(desc, NC_FILTER_POINT);
    Texture *t = lookup(id);
    if (!t)
        return (NcRenderTexture){0};
    t->samples = samples;
    desc.sample_count = samples;
    if (samples > 1)
    {
        desc.usage = (sg_image_usage){.color_attachment = true};
        t->msaa = sg_make_image(&desc);
        if (sg_query_image_state(t->msaa) != SG_RESOURCESTATE_VALID)
            goto fail;
        t->attachments.resolves[0] = sg_make_view(&(sg_view_desc){.resolve_attachment.image = t->image});
        if (sg_query_view_state(t->attachments.resolves[0]) != SG_RESOURCESTATE_VALID)
            goto fail;
    }
    t->attachments.colors[0] =
        sg_make_view(&(sg_view_desc){.color_attachment.image = samples > 1 ? t->msaa : t->image});
    desc.usage = (sg_image_usage){.depth_stencil_attachment = true};
    desc.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
    // A single-sample depth image can have a separate sampled view.
    // The parent target owns its lifetime. MSAA depth needs a resolve.
    if (samples == 1)
    {
        t->depth_id = create_texture(desc, NC_FILTER_POINT);
        Texture *depth = lookup(t->depth_id);
        if (!depth)
            goto fail;
        depth->owned_depth = true;
        t->depth = depth->image;
    }
    else
        t->depth = sg_make_image(&desc);
    if (sg_query_image_state(t->depth) != SG_RESOURCESTATE_VALID)
        goto fail;
    t->attachments.depth_stencil = sg_make_view(&(sg_view_desc){.depth_stencil_attachment.image = t->depth});
    if (sg_query_view_state(t->attachments.depth_stencil) != SG_RESOURCESTATE_VALID ||
        sg_query_view_state(t->attachments.colors[0]) != SG_RESOURCESTATE_VALID)
        goto fail;
    return (NcRenderTexture){
        .id = id, .width = w, .height = h, .texture = {id, w, h, 1, 0, 0},
        .depth = t->depth_id ? (NcTexture){t->depth_id, w, h, 1, 0, 0} : (NcTexture){0},
        .samples = samples};
fail:
    release_texture(id);
    return (NcRenderTexture){0};
}
static NcRenderTexture native_load_render_texture(int w, int h)
{
    return native_load_render_texture_msaa(w, h, 1);
}
static bool native_texture_mode_active(void)
{
    return gpu.target != 0;
}
static bool native_target_size(int *w, int *h)
{
    Texture *t = lookup(gpu.target);
    if (w)
        *w = t ? t->width : nc.fb_width;
    if (h)
        *h = t ? t->height : nc.fb_height;
    return t != NULL;
}
static Texture *current(void)
{
    return lookup(gpu.target ? gpu.target : gpu.window);
}
static bool begin_pass(const NcColor *clear, bool stencil)
{
    if (gpu.pass)
        return true;
    Texture *t = current();
    if (!t)
        return false;
    sg_pass pass = {.attachments = t->attachments};
    sg_load_action load = t->initialized ? SG_LOADACTION_LOAD : SG_LOADACTION_CLEAR;
    pass.action.colors[0].load_action = clear ? SG_LOADACTION_CLEAR : load;
    if (clear)
        pass.action.colors[0].clear_value =
            (sg_color){clear->r / 255.f, clear->g / 255.f, clear->b / 255.f, clear->a / 255.f};
    pass.action.depth.load_action = clear ? SG_LOADACTION_CLEAR : load;
    pass.action.depth.clear_value = 1;
    pass.action.depth.store_action = SG_STOREACTION_STORE;
    pass.action.stencil.load_action = stencil ? SG_LOADACTION_CLEAR : load;
    pass.action.stencil.store_action = SG_STOREACTION_STORE;
    sg_begin_pass(&pass);
    t->initialized = gpu.pass = true;
    return true;
}
static void native_clear(NcColor color)
{
    finish_pass();
    begin_pass(&color, false);
}
static bool native_clear_stencil(void)
{
    finish_pass();
    return begin_pass(NULL, true);
}

static unsigned native_buffer(const void *data, size_t bytes, bool indices)
{
    if (!data || !bytes || !sg_isvalid())
        return 0;
    sg_buffer b = sg_make_buffer(&(sg_buffer_desc){.usage.index_buffer = indices,
                                                   .usage.vertex_buffer = !indices,
                                                   .usage.copy_dst = true,
                                                   .data = {data, bytes}});
    if (sg_query_buffer_state(b) == SG_RESOURCESTATE_VALID)
    {
        if (indices && bytes % 12 == 0 && bytes <= SIZE_MAX / 2)
        {
            EdgeList *list = calloc(1, sizeof *list);
            if (list)
            {
                list->triangles = malloc(bytes);
                if (list->triangles)
                {
                    memcpy(list->triangles, data, bytes);
                    list->source = b.id;
                    list->count = bytes / sizeof(unsigned);
                    list->next = gpu.edges;
                    gpu.edges = list;
                }
                else
                    free(list);
            }
        }
        return b.id;
    }
    sg_destroy_buffer(b);
    return 0;
}
static sg_buffer wire_indices(unsigned id)
{
    for (EdgeList *list = gpu.edges; list; list = list->next)
    {
        if (list->source != id)
            continue;
        if (list->lines.id)
            return list->lines;
        size_t bytes = list->count * 2 * sizeof(unsigned);
        unsigned *edges = malloc(bytes);
        if (!edges)
            break;
        for (size_t i = 0; i < list->count; i++)
        {
            edges[2 * i] = list->triangles[i];
            edges[2 * i + 1] = list->triangles[i % 3 == 2 ? i - 2 : i + 1];
        }
        sg_buffer b = sg_make_buffer(&(sg_buffer_desc){.usage.index_buffer = true, .data = {edges, bytes}});
        free(edges);
        if (sg_query_buffer_state(b) != SG_RESOURCESTATE_VALID)
        {
            sg_destroy_buffer(b);
            break;
        }
        free(list->triangles);
        list->triangles = NULL;
        list->lines = b;
        return b;
    }
    return (sg_buffer){0};
}
static void release_edges(EdgeList **entry)
{
    EdgeList *list = *entry;
    *entry = list->next;
    sg_destroy_buffer(list->lines);
    free(list->triangles);
    free(list);
}
// Resizable-mesh storage: allocate `capacity` bytes and fill the first
// `bytes` (the caller uploads further data through native_update_buffer
// while it fits). Mirrors nc__glop_buffer_storage in the GL path.
static unsigned native_buffer_storage(const void *data, size_t bytes, size_t capacity, bool indices)
{
    if (!sg_isvalid() || capacity > SIZE_MAX || bytes > capacity ||
        (!data && bytes) || (data && !bytes) || !capacity)
        return 0;
    if (bytes == capacity)
        return native_buffer(data, bytes, indices);
    // Allocate the full capacity, then upload the initial slice through the
    // staging stream: the same copy path native_update_buffer uses.
    sg_buffer b = sg_make_buffer(&(sg_buffer_desc){.size = capacity,
                                                   .usage.index_buffer = indices,
                                                   .usage.vertex_buffer = !indices,
                                                   .usage.copy_dst = true});
    if (sg_query_buffer_state(b) != SG_RESOURCESTATE_VALID)
    {
        sg_destroy_buffer(b);
        return 0;
    }
    if (data && bytes)
    {
        finish_pass();
        sg_buffer src = stream(data, bytes, true);
        if (src.id)
            sg_copy_buffer_to_buffer(
                &(sg_copy_buffer_to_buffer_desc){.src.buffer = src, .dst.buffer = b, .size = bytes});
    }
    return b.id;
}
static void native_free_buffer(unsigned id)
{
    if (!id || !sg_isvalid())
        return;
    native_flush_batch();
    for (EdgeList **entry = &gpu.edges; *entry; entry = &(*entry)->next)
    {
        if ((*entry)->source == id)
        {
            release_edges(entry);
            break;
        }
    }
    sg_destroy_buffer((sg_buffer){id});
}
// Bind each transient buffer only after its last CPU write in a frame.
static sg_buffer stream(const void *data, size_t bytes, bool staging)
{
    // The stream pool is per-frame scratch for batched vertex uploads; a
    // scene like the atlas path (one vertex+index upload per visible entry)
    // legitimately needs thousands per frame, so the pool grows on demand
    // instead of failing at a fixed size (the GL path never had a cap).
    if (gpu.used == gpu.stream_capacity)
    {
        int capacity = gpu.stream_capacity ? gpu.stream_capacity * 2 : 1024;
        if (capacity > 1 << 20)
        {
            nc_log(NC_LOG_ERROR, "Frame exceeded the GPU stream pool");
            return (sg_buffer){0};
        }
        sg_buffer *grown = realloc(gpu.streams, (size_t)capacity * sizeof(*grown));
        if (!grown)
        {
            nc_log(NC_LOG_ERROR, "Frame exceeded the GPU stream pool");
            return (sg_buffer){0};
        }
        memset(grown + gpu.stream_capacity, 0,
               (size_t)(capacity - gpu.stream_capacity) * sizeof(*grown));
        gpu.streams = grown;
        gpu.stream_capacity = capacity;
    }
    sg_buffer *b = &gpu.streams[gpu.used++];
    if (b->id && (sg_query_buffer_size(*b) < bytes || sg_query_buffer_usage(*b).staging_buffer != staging))
    {
        sg_destroy_buffer(*b);
        *b = (sg_buffer){0};
    }
    if (!b->id)
        *b = sg_make_buffer(&(sg_buffer_desc){.size = bytes,
                                              .usage = {.vertex_buffer = !staging,
                                                        .write_transient = true,
                                                        .staging_buffer = staging,
                                                        .copy_src = staging}});
    if (sg_query_buffer_state(*b) != SG_RESOURCESTATE_VALID)
        return (sg_buffer){0};
    sg_write_buffer_transient(&(sg_write_buffer_desc){.src.data = {data, bytes}, .dst.buffer = *b});
    return *b;
}
static bool native_update_buffer(unsigned id, const void *data, size_t bytes)
{
    sg_buffer dst = {id};
    if (!id || !data || !bytes || !sg_isvalid() || sg_query_buffer_size(dst) < bytes)
        return false;
    finish_pass();
    sg_buffer src = stream(data, bytes, true);
    if (!src.id)
        return false;
    sg_copy_buffer_to_buffer(
        &(sg_copy_buffer_to_buffer_desc){.src.buffer = src, .dst.buffer = dst, .size = bytes});
    return true;
}
static sg_pipeline pipeline(Pipeline key)
{
    for (int i = 0; i < gpu.count; i++)
        if (!memcmp(&gpu.keys[i], &key, sizeof key))
            return gpu.pipelines[i];
    sg_pipeline_desc d = {0};
    d.shader = key.program ? (sg_shader){key.program} : key.sky ? gpu.sky : key.skin ? gpu.skinned : gpu.draw;
    d.colors[0].pixel_format = key.screen ? SG_PIXELFORMAT_BGRA8 : SG_PIXELFORMAT_RGBA8;
    d.colors[0].blend = key.blend;
    d.depth.pixel_format = key.screen ? SG_PIXELFORMAT_NONE : SG_PIXELFORMAT_DEPTH_STENCIL;
    d.depth.write_enabled = key.write;
    d.depth.compare = key.test ? SG_COMPAREFUNC_LESS_EQUAL : SG_COMPAREFUNC_ALWAYS;
    d.sample_count = key.samples;
    d.stencil = key.stencil;
    d.cull_mode = key.cull;
    d.face_winding = SG_FACEWINDING_CCW;
    d.index_type = key.indexed ? SG_INDEXTYPE_UINT32 : SG_INDEXTYPE_NONE;
    d.primitive_type = key.lines ? SG_PRIMITIVETYPE_LINES : SG_PRIMITIVETYPE_TRIANGLES;
    d.layout.buffers[0].stride = sizeof(NcVertex3D);
    d.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
    if (!key.sky)
    {
        d.layout.attrs[1].format = SG_VERTEXFORMAT_FLOAT3;
        d.layout.attrs[2].format = SG_VERTEXFORMAT_FLOAT2;
        d.layout.attrs[3].format = SG_VERTEXFORMAT_FLOAT4;
        d.layout.buffers[1].step_func = SG_VERTEXSTEP_PER_INSTANCE;
        for (int i = 4; i < (key.skin ? 10 : 8); i++)
        {
            d.layout.attrs[i].buffer_index = i < 8 ? 1 : 2;
            d.layout.attrs[i].format = SG_VERTEXFORMAT_FLOAT4;
        }
    }
    if (gpu.count >= PIPELINES)
    {
        sg_destroy_pipeline(gpu.pipelines[0]);
        gpu.count--;
        gpu.keys[0] = gpu.keys[gpu.count];
        gpu.pipelines[0] = gpu.pipelines[gpu.count];
    }
    sg_pipeline p = sg_make_pipeline(&d);
    if (sg_query_pipeline_state(p) != SG_RESOURCESTATE_VALID)
    {
        sg_destroy_pipeline(p);
        return (sg_pipeline){0};
    }
    gpu.keys[gpu.count] = key;
    gpu.pipelines[gpu.count++] = p;
    return p;
}
static void rgba(float v[4], NcColor c)
{
    v[0] = c.r / 255.f;
    v[1] = c.g / 255.f;
    v[2] = c.b / 255.f;
    v[3] = c.a / 255.f;
}
static void submit(Pipeline key, sg_bindings bindings, int count, int instances, NcMat4 matrix, NcColor tint,
                   unsigned tex, bool unlit)
{
    if (gpu.in_shadow)
    {
        // Depth-only recording: transform with the light matrix, draw
        // through the shadow pipeline; the pass is already open.
        camera_t camera;
        memcpy(camera.projection, gpu.light_view[gpu.slice].m, sizeof camera.projection);
        rgba(camera.tint, NC_WHITE);
        bindings.views[0] = lookup(gpu.white)->view;
        bindings.samplers[0] = lookup(gpu.white)->sampler;
        sg_apply_pipeline(gpu.shadow_pipeline[key.skin]);
        sg_apply_bindings(&bindings);
        sg_apply_uniforms(UB_camera, &SG_RANGE(camera));
        if (key.skin)
            sg_apply_uniforms(UB_bones, &SG_RANGE(gpu.bones));
        sg_draw(0, count, instances);
        gpu.stats.draw_calls++;
        gpu.stats.triangles += count / 3 * instances;
        return;
    }
    Texture *t = lookup(tex ? tex : gpu.white);
    Texture *target = current();
    // Attachment images become sampleable after their first pass ends.
    bool has_shadow = gpu.shadow_target && gpu.shadow_target->initialized;
    if (!t || t->cube != key.sky)
        return;
    if (!key.screen && (!target || gpu.skip || target == t || (tex && target->depth_id == tex) ||
                        !begin_pass(NULL, false)))
        return;
    key.indexed = bindings.index_buffer.id != 0;
    key.samples = key.screen ? 1 : current()->samples;
    Program *custom = !key.screen && !renderer3d.active && gpu.effect >= 5 ? &gpu.programs[gpu.effect] : NULL;
    if (custom)
        key.program = custom->handle.id;
    sg_pipeline p = pipeline(key);
    if (!p.id)
        return;
    sg_apply_pipeline(p);
    if (!key.screen)
    {
        int *s = gpu.scissor;
        if (gpu.clip)
            sg_apply_scissor_rect(s[0], s[1], s[2], s[3], true);
        else
            sg_apply_scissor_rect(0, 0, current()->width, current()->height, true);
    }
    bindings.views[0] = t->view;
    bindings.samplers[0] = t->sampler;
    // The 'draw' shader declares sampler slots beyond the material texture
    // (maps on 3/4/5, shadow on 2, the placeholder cube on 1): every draw
    // through that shader - including the screen blit - must bind all of
    // them or sokol's validation flags a missing binding (and Vulkan
    // samples unbound descriptors).
    {
        if (!key.sky)
        {
            Texture *white = lookup(gpu.white);
            Texture *ibl = lookup(custom ? custom->cube : gpu.ibl.id);
            if (!ibl || !ibl->cube)
                ibl = lookup(gpu.white_cube);
            bindings.views[1] = ibl ? ibl->view : white->view;
            bindings.samplers[1] = ibl ? ibl->sampler : white->sampler;
            bindings.views[2] = has_shadow ? gpu.shadow_target->view : white->view;
            bindings.samplers[2] = has_shadow ? gpu.shadow_target->sampler : white->sampler;
            Texture *aux = lookup(nc__effect.auxiliary ? nc__effect.auxiliary : gpu.maps.normal.id);
            bindings.views[3] = aux ? aux->view : white->view;
            bindings.samplers[3] = aux ? aux->sampler : white->sampler;
            bindings.views[4] = lookup(gpu.maps.orm.id) ? lookup(gpu.maps.orm.id)->view : white->view;
            bindings.samplers[4] = lookup(gpu.maps.orm.id) ? lookup(gpu.maps.orm.id)->sampler : white->sampler;
            bindings.views[5] = lookup(gpu.maps.emissive.id) ? lookup(gpu.maps.emissive.id)->view : white->view;
            bindings.samplers[5] = lookup(gpu.maps.emissive.id) ? lookup(gpu.maps.emissive.id)->sampler : white->sampler;
        }
    }
    sg_apply_bindings(&bindings);
    camera_t camera;
    memcpy(camera.projection, matrix.m, sizeof matrix.m);
    rgba(camera.tint, tint);
    sg_apply_uniforms(UB_camera, &SG_RANGE(camera));
    if (!key.sky)
    {
        lighting_t light = gpu.lights;
        light_cull(&light); // fill the 8 slots from the light table
        if (unlit)
            light.ambient[3] = 0;
        else if (light.ambient[3] == 0)
        {
            // The shader reserves zero alpha for unlit draws.
            memset(light.ambient, 0, 3 * sizeof(float));
            light.ambient[3] = 1;
        }
        if (!renderer3d.active || key.screen)
            light.limits[0] = light.limits[1] = 0;
        light.effect[0] = 1.f / t->width;
        light.effect[1] = 1.f / t->height;
        light.effect[2] = key.screen || renderer3d.active ? 0 : (float)gpu.effect;
        // PBR material + maps + IBL + shadow response.
        light.material[0] = gpu.material_metallic;
        light.material[1] = gpu.material_roughness;
        light.material[2] = gpu.material_specular;
        light.material[3] = (gpu.maps.normal.id || gpu.maps.orm.id) && !unlit ? 1 : 0;
        light.emissive[0] = gpu.maps.emissive_factor.r / 255.f;
        light.emissive[1] = gpu.maps.emissive_factor.g / 255.f;
        light.emissive[2] = gpu.maps.emissive_factor.b / 255.f;
        light.emissive[3] = gpu.maps.emissive.id && !unlit ? 1 : 0;
        light.ibl[0] = light.ibl[1] = light.ibl[2] = 1.f;
        light.ibl[3] = renderer3d.active && !unlit ? gpu.ibl_strength : 0;
        light.shadow[0] = gpu.shadow_strength;
        if (!has_shadow || !renderer3d.active || unlit)
            light.shadow[1] = 0;
        light.shadow[3] = (float)gpu.splits;
        light.map_flags[0] = gpu.maps.normal.id && !unlit;
        light.map_flags[1] = gpu.maps.orm.id && !unlit;
        memcpy(light.cascade_ends, gpu.cascade_ends, sizeof gpu.cascade_ends);
        if (!key.screen && !renderer3d.active)
        {
            memcpy(light.fxParams,nc__effect.params,sizeof nc__effect.params);
            memcpy(light.fxAmbient,nc__effect.ambient,sizeof nc__effect.ambient);
            memcpy(light.fxLights,nc__effect.lights,sizeof nc__effect.lights);
            memcpy(light.fxColors,nc__effect.colors,sizeof nc__effect.colors);
        }
        light.shadow[2] = 0.0015f; // depth bias in light units
        memcpy(light.light_view, gpu.light_view, sizeof gpu.light_view);
        if (custom)
            light = custom->values;
        sg_apply_uniforms(UB_lighting, &SG_RANGE(light));
        if (key.skin)
            sg_apply_uniforms(UB_bones, &SG_RANGE(gpu.bones));
    }
    sg_draw(0, count, instances);
    if (!key.screen)
    {
        gpu.stats.draw_calls++;
        if (!key.lines)
            gpu.stats.triangles += count / 3 * instances;
        gpu.stats.vertices += (key.lines && key.indexed ? count / 2 : count) * instances;
    }
}
static void native_flush_batch(void)
{
    if (gpu.instances)
    {
        sg_bindings b = {0};
        b.vertex_buffers[0].id = gpu.mesh.vbo;
        b.index_buffer.id = gpu.mesh.ibo;
        b.vertex_buffers[1] = stream(gpu.transforms, gpu.instances * sizeof(NcMat4), false);
        b.vertex_buffers[2].id = gpu.skin;
        Pipeline key = gpu.state;
        key.skin = gpu.skin != 0;
        key.lines = gpu.wire;
        int count = gpu.mesh.index_count;
        if (key.lines)
        {
            b.index_buffer = wire_indices(gpu.mesh.ibo);
            count = count <= INT_MAX / 2 ? count * 2 : 0;
        }
        if (b.vertex_buffers[1].id && b.index_buffer.id && count)
            submit(key, b, count, gpu.instances, gpu.view, gpu.tint, gpu.texture, gpu.unlit);
        gpu.instances = 0;
    }
    if (gpu.vertex_count)
    {
        sg_bindings b = {0};
        b.vertex_buffers[0] = stream(gpu.vertices, gpu.vertex_count * sizeof(NcVertex3D), false);
        b.vertex_buffers[1] = gpu.identity;
        if (b.vertex_buffers[0].id)
            submit(gpu.state, b, gpu.vertex_count, 1, gpu.projection, NC_WHITE, gpu.texture, true);
        gpu.vertex_count = 0;
    }
}
static void native_batch_triangle(unsigned tex, const NcVertex2D v[3])
{
    if (!nc.ready || !v)
        return;
    if (gpu.instances || tex != gpu.texture || gpu.vertex_count + 3 > BATCH)
        native_flush_batch();
    gpu.texture = tex;
    for (int i = 0; i < 3; i++)
        gpu.vertices[gpu.vertex_count++] =
            (NcVertex3D){v[i].x, v[i].y, 0, 0, 0, 1, v[i].u, v[i].v, v[i].r, v[i].g, v[i].b, v[i].a};
}
static void native_batch_quad(unsigned tex, const NcVertex2D v[4])
{
    native_batch_triangle(tex, v);
    native_batch_triangle(tex, (NcVertex2D[]){v[0], v[2], v[3]});
}
static void native_draw_mesh(const NcMesh *mesh, NcMat4 model, unsigned tex, NcColor tint, bool unlit)
{
    if (!renderer3d.active || !mesh || !mesh->vbo || !mesh->ibo || mesh->index_count < 1)
        return;
    if (gpu.vertex_count || gpu.instances == INSTANCES || gpu.instances >= INT_MAX / mesh->index_count ||
        gpu.texture != tex || gpu.mesh.vbo != mesh->vbo || gpu.mesh.ibo != mesh->ibo ||
        gpu.mesh.index_count != mesh->index_count || memcmp(&gpu.tint, &tint, sizeof tint) ||
        gpu.unlit != unlit)
        native_flush_batch();
    gpu.texture = tex;
    gpu.mesh = *mesh;
    gpu.unlit = unlit;
    gpu.tint = tint;
    gpu.transforms[gpu.instances++] = model;
}
static void native_draw_mesh_instanced(NcMesh mesh, NcTexture tex, const NcMat4 *matrices, int count,
                                       NcColor tint)
{
    if (matrices)
        for (int i = 0; i < count; i++)
            native_draw_mesh(&mesh, matrices[i], tex.id, tint, false);
}
static bool native_is_instancing_supported(void)
{
    return sg_isvalid();
}
static void native_set_skin(unsigned buffer, const NcMat4 *palette, int count)
{
    native_flush_batch();
    gpu.skin = 0;
    if (buffer && palette && count > 0 && count <= 48)
    {
        memcpy(gpu.bones.palette, palette, count * sizeof(*palette));
        gpu.skin = buffer;
    }
}
static void native_set_blend_custom(NcBlendFactor src, NcBlendFactor dst, NcBlendEquation eq)
{
    if ((unsigned)src > NC_FACTOR_ONE_MINUS_DST_ALPHA || (unsigned)dst > NC_FACTOR_ONE_MINUS_DST_ALPHA ||
        (unsigned)eq > NC_EQUATION_REVERSE_SUBTRACT)
        return;
    native_flush_batch();
    sg_blend_state *b = &gpu.state.blend;
    b->enabled = true;
    b->src_factor_rgb = (sg_blend_factor)(SG_BLENDFACTOR_ZERO + src);
    b->dst_factor_rgb = (sg_blend_factor)(SG_BLENDFACTOR_ZERO + dst);
    b->src_factor_alpha = SG_BLENDFACTOR_ONE;
    b->dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
    b->op_rgb = (sg_blend_op)(SG_BLENDOP_ADD + eq);
    gpu.stats.state_changes++;
}
static void native_set_blend_mode(NcBlendMode mode)
{
    NcBlendFactor src = NC_FACTOR_SRC_ALPHA, dst = NC_FACTOR_ONE_MINUS_SRC_ALPHA;
    if (mode == NC_BLEND_ADD || mode == NC_BLEND_SUBTRACT)
        dst = NC_FACTOR_ONE;
    if (mode == NC_BLEND_MULTIPLY)
        src = NC_FACTOR_DST_COLOR;
    if (mode == NC_BLEND_PREMULTIPLIED)
        src = NC_FACTOR_ONE;
    native_set_blend_custom(src, dst,
                            mode == NC_BLEND_SUBTRACT ? NC_EQUATION_REVERSE_SUBTRACT : NC_EQUATION_ADD);
    gpu.state.blend.enabled = mode != NC_BLEND_NONE;
}
static bool native_set_stencil_mode(NcStencilMode mode, unsigned char reference)
{
    if (!nc.ready || (unsigned)mode > NC_STENCIL_NOT_EQUAL)
        return false;
    native_flush_batch();
    sg_stencil_face_state face = {.compare = mode == NC_STENCIL_EQUAL       ? SG_COMPAREFUNC_EQUAL
                                             : mode == NC_STENCIL_NOT_EQUAL ? SG_COMPAREFUNC_NOT_EQUAL
                                                                            : SG_COMPAREFUNC_ALWAYS,
                                  .pass_op =
                                      mode == NC_STENCIL_WRITE ? SG_STENCILOP_REPLACE : SG_STENCILOP_KEEP};
    gpu.state.stencil = (sg_stencil_state){.enabled = mode != NC_STENCIL_OFF,
                                           .front = face,
                                           .back = face,
                                           .ref = reference,
                                           .read_mask = 255,
                                           .write_mask = 255};
    return true;
}
static void native_begin_scissor(int x, int y, int w, int h)
{
    native_flush_batch();
    Texture *t = current();
    if (!t)
        return;
    double sx = gpu.target ? 1.0 : (double)t->width / fmax(1, nc.window_width);
    double sy = gpu.target ? 1.0 : (double)t->height / fmax(1, nc.window_height);
    double x2 = (double)x + w, y2 = (double)y + h;
    int *s = gpu.scissor;
    s[0] = (int)round(fmax(0, fmin(t->width, fmin(x, x2) * sx)));
    s[1] = (int)round(fmax(0, fmin(t->height, fmin(y, y2) * sy)));
    s[2] = (int)round(fmax(0, fmin(t->width, fmax(x, x2) * sx))) - s[0];
    s[3] = (int)round(fmax(0, fmin(t->height, fmax(y, y2) * sy))) - s[1];
    gpu.skip = !s[2] || !s[3];
    gpu.clip = true;
}
static void native_end_scissor(void)
{
    native_flush_batch();
    gpu.skip = gpu.clip = false;
}
static void reset_projection(void)
{
    nc.active_view = (NcCamera2D){.zoom=1};
    int w, h;
    if (!native_target_size(&w, &h))
    {
        w = nc.window_width;
        h = nc.window_height;
    }
    gpu.base = gpu.projection = nc_mat4_ortho(0, w > 0 ? w : 1, h > 0 ? h : 1, 0, -1, 1);
    gpu.clip = gpu.skip = false;
}
static void native_begin_mode2d(NcCamera2D camera)
{
    nc.active_view = camera;
    native_flush_batch();
    NcMat4 m = nc_mat4_multiply(gpu.base, nc_mat4_translate(camera.offset.x, camera.offset.y, 0));
    m = nc_mat4_multiply(m, nc_mat4_rotate_z(-camera.rotation));
    m = nc_mat4_multiply(m, nc_mat4_scale(camera.zoom, camera.zoom, 1));
    gpu.projection = nc_mat4_multiply(m, nc_mat4_translate(-camera.target.x, -camera.target.y, 0));
}
static void native_end_mode2d(void)
{
    nc.active_view = (NcCamera2D){.zoom=1};
    native_flush_batch();
    gpu.projection = gpu.base;
}
static void native_begin_texture_mode(NcRenderTexture target)
{
    Texture *t = lookup(target.id);
    if (!t || !t->samples || gpu.target)
        return;
    finish_pass();
    gpu.target = target.id;
    reset_projection();
}
static void native_end_texture_mode(void)
{
    finish_pass();
    gpu.target = 0;
    reset_projection();
}
static void native_unload_render_texture(NcRenderTexture target)
{
    if (!target.id)
        return;
    if (target.id == gpu.target)
        native_end_texture_mode();
    release_texture(target.id);
}
static void native_set_depth_test(bool enabled)
{
    native_flush_batch();
    gpu.state.test = enabled;
}
static void native_set_depth_write(bool enabled)
{
    native_flush_batch();
    gpu.state.write = enabled;
}
static void native_set_cull_mode(NcCullMode mode)
{
    native_flush_batch();
    gpu.state.cull = mode == NC_CULL_BACK    ? SG_CULLMODE_BACK
                     : mode == NC_CULL_FRONT ? SG_CULLMODE_FRONT
                                             : SG_CULLMODE_NONE;
}
static void native_set_wireframe(bool enabled)
{
    native_flush_batch();
    gpu.wire = enabled;
}
static void native_set_fog(NcColor color, float start, float end)
{
    native_flush_batch();
    rgba(gpu.lights.fog, color);
    gpu.lights.limits[0] = start;
    gpu.lights.limits[1] = end;
}
static void native_set_ambient_light(NcColor color)
{
    native_flush_batch();
    rgba(gpu.lights.ambient, color);
}
// Light table beyond the shader batch: NC_MAX_LIGHTS stored, the uniform
// block's 8 filled by culling (all enabled directionals first in slot
// order, then point lights by contribution), mirroring the GL path.
static NcLight light_table[NC_MAX_LIGHTS];
static void native_set_light(int index, NcLight light)
{
    if ((unsigned)index >= NC_MAX_LIGHTS)
        return;
    native_flush_batch();
    light_table[index] = light;
    light_table[index].direction = light.type == NC_LIGHT_POINT
                                       ? nc_vec3(0, 0, 0)
                                       : nc_vec3_normalize(light.direction);
}
// Fill the 8 uniform slots from the table; returns the selected count.
static int light_cull(lighting_t *out)
{
    int count = 0;
    for (int i = 0; i < NC_MAX_LIGHTS && count < NC_LIGHT_BATCH; i++)
        if (light_table[i].enabled && light_table[i].type == NC_LIGHT_DIRECTIONAL)
            count++;
    // (slot order pass; fill happens below)
    int batch[NC_LIGHT_BATCH];
    count = 0;
    for (int i = 0; i < NC_MAX_LIGHTS && count < NC_LIGHT_BATCH; i++)
        if (light_table[i].enabled && light_table[i].type == NC_LIGHT_DIRECTIONAL)
            batch[count++] = i;
    int candidates[NC_MAX_LIGHTS];
    float scores[NC_MAX_LIGHTS];
    int n = 0;
    if (count < NC_LIGHT_BATCH)
    {
        for (int i = 0; i < NC_MAX_LIGHTS; i++)
        {
            const NcLight *l = &light_table[i];
            if (!l->enabled || l->type == NC_LIGHT_DIRECTIONAL)
                continue;
            NcVec3 to_scene = nc_vec3_sub((NcVec3){gpu.lights.eye[0], gpu.lights.eye[1], gpu.lights.eye[2]},
                                           l->position);
            float dist = nc_vec3_length(to_scene);
            float energy = (l->color.r + l->color.g + l->color.b) / 765.0f * (l->color.a / 255.0f);
            float r = l->range > 0.0f ? l->range : 1.0f;
            scores[n] = energy / (1.0f + dist / r);
            candidates[n] = i;
            n++;
        }
        for (int a = 0; a < n; a++)
            for (int b = a; b > 0 && scores[b] > scores[b - 1]; b--)
            {
                int ti = candidates[b]; candidates[b] = candidates[b - 1]; candidates[b - 1] = ti;
                float ts = scores[b]; scores[b] = scores[b - 1]; scores[b - 1] = ts;
            }
        for (int k = 0; k < n && count < NC_LIGHT_BATCH; k++)
            batch[count++] = candidates[k];
    }
    for (int i = 0; i < NC_LIGHT_BATCH; i++)
    {
        float *source = out->sources[i];
        float *col = out->colors[i];
        if (i >= count)
        {
            memset(source, 0, sizeof(float) * 4);
            memset(col, 0, sizeof(float) * 4);
            continue;
        }
        const NcLight *l = &light_table[batch[i]];
        bool point = l->type != NC_LIGHT_DIRECTIONAL;
        out->cones[i][0] = l->direction.x;
        out->cones[i][1] = l->direction.y;
        out->cones[i][2] = l->direction.z;
        out->cones[i][3] = l->type == NC_LIGHT_SPOT ? cosf(l->angle) : -1;
        if (batch[i] == gpu.shadow_source)
            out->shadow[1] = (float)(i+1);
        NcVec3 v = point ? l->position : nc_vec3_scale(l->direction, -1);
        source[0] = v.x;
        source[1] = v.y;
        source[2] = v.z;
        source[3] = point ? fmaxf(l->range, 0) : -1;
        rgba(col, l->color);
    }
    return count;
}
static void native_set_material(float metallic, float roughness, float specular)
{
    native_flush_batch();
    if (!isfinite(metallic) || !isfinite(roughness) || !isfinite(specular))
        return;
    gpu.material_metallic = nc_clamp(metallic, 0.f, 1.f);
    gpu.material_roughness = nc_clamp(roughness, 0.f, 1.f);
    gpu.material_specular = nc_clamp(specular, 0.f, 1.f);
}
static void native_set_material_maps(const NcMaterialMaps *maps)
{
    native_flush_batch();
    if (!maps || (!maps->normal.id && !maps->orm.id && !maps->emissive.id))
    {
        memset(&gpu.maps, 0, sizeof gpu.maps);
        return;
    }
    gpu.maps = *maps;
}
static void native_set_ibl(NcCubemap environment, float strength)
{
    native_flush_batch();
    if (!isfinite(strength) || strength <= 0.f || !environment.id)
        strength = 0.f;
    gpu.ibl = environment;
    gpu.ibl_strength = strength;
}
// Light-space orthographic view-projection for the shadow pass (same
// framing as the GL path: eye two extents behind the center, 0.1..4*e
// depth range). The shader normalizes clip to 0..1 itself, so no bias.
static NcMat4 shadow_viewproj(NcVec3 direction, NcVec3 center, float extents)
{
    NcVec3 dir = nc_vec3_normalize(direction);
    NcVec3 eye = nc_vec3_sub(center, nc_vec3_scale(dir, extents * 2.0f));
    NcMat4 view = nc_mat4_look_at(eye, center, fabsf(dir.y) > .99f ? nc_vec3(0,0,1) : nc_vec3(0,1,0));
    NcMat4 proj = nc_mat4_ortho(-extents, extents, -extents, extents, 0.1f, extents * 4.0f);
    return nc_mat4_multiply(proj, view);
}
static bool create_shadow_pass(bool skin)
{
    gpu.shadow_shader[skin] = sg_make_shader(skin ? shadow_skinned_shader_desc(sg_query_backend()) :
                                            shadow_shader_desc(sg_query_backend()));
    if (sg_query_shader_state(gpu.shadow_shader[skin]) != SG_RESOURCESTATE_VALID)
    {
        sg_destroy_shader(gpu.shadow_shader[skin]);
        gpu.shadow_shader[skin] = (sg_shader){0};
        nc_log(NC_LOG_WARNING, "shadow pass unavailable: shader creation failed");
        return false;
    }
    sg_pipeline_desc d = {0};
    d.shader = gpu.shadow_shader[skin];
    d.colors[0].pixel_format = SG_PIXELFORMAT_NONE;
    d.depth.pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL;
    d.depth.write_enabled = true;
    d.depth.compare = SG_COMPAREFUNC_LESS;
    d.cull_mode = SG_CULLMODE_BACK;
    d.face_winding = SG_FACEWINDING_CCW;
    d.index_type = SG_INDEXTYPE_UINT32;
    d.layout.buffers[0].stride = sizeof(NcVertex3D);
    d.layout.attrs[0].format = SG_VERTEXFORMAT_FLOAT3;
    d.layout.attrs[1].format = SG_VERTEXFORMAT_FLOAT3;
    d.layout.attrs[2].format = SG_VERTEXFORMAT_FLOAT2;
    d.layout.attrs[3].format = SG_VERTEXFORMAT_FLOAT4;
    d.layout.buffers[1].step_func = SG_VERTEXSTEP_PER_INSTANCE;
    for (int i = 4; i < (skin ? 10 : 8); i++)
        d.layout.attrs[i].buffer_index = i < 8 ? 1 : 2, d.layout.attrs[i].format = SG_VERTEXFORMAT_FLOAT4;
    gpu.shadow_pipeline[skin] = sg_make_pipeline(&d);
    if (sg_query_pipeline_state(gpu.shadow_pipeline[skin]) != SG_RESOURCESTATE_VALID)
    {
        sg_destroy_pipeline(gpu.shadow_pipeline[skin]);
        gpu.shadow_pipeline[skin] = (sg_pipeline){0};
        nc_log(NC_LOG_WARNING, "shadow pass unavailable: pipeline creation failed");
        return false;
    }
    return true;
}

static bool shadow_target(int splits)
{
    if (gpu.shadow_target && gpu.splits == splits)
        return true;
    int side = splits > 1 ? 1024 : 2048;
    sg_image_desc desc = {.width = side*splits, .height = side, .sample_count = 1,
                          .pixel_format = SG_PIXELFORMAT_DEPTH_STENCIL, .label = "shadow-depth",
                          .usage = {.depth_stencil_attachment = true, .copy_src = true}};
    unsigned id = create_texture(desc, NC_FILTER_POINT);
    Texture *target = lookup(id);
    if (!target)
        return false;
    target->attachments.depth_stencil = sg_make_view(&(sg_view_desc){
        .depth_stencil_attachment.image = target->image});
    if (sg_query_view_state(target->attachments.depth_stencil) != SG_RESOURCESTATE_VALID)
    {
        release_texture(id);
        return false;
    }
    if (gpu.shadow_target)
        release_texture((unsigned)(gpu.shadow_target - gpu.textures));
    gpu.shadow_target = target;
    gpu.splits = splits;
    return true;
}

static void set_shadow_tile(int slice)
{
    int size = gpu.shadow_target->height;
    gpu.slice = slice;
    sg_apply_viewport(slice * size, 0, size, size, true);
    sg_apply_scissor_rect(slice * size, 0, size, size, true);
}

static bool start_shadow(int splits, NcLightType type, NcVec3 position, NcVec3 dir)
{
    if (!renderer3d.active || gpu.in_shadow || !gpu.shadow_pipeline[0].id || !gpu.shadow_pipeline[1].id || splits < 1 || splits > 4)
        return false;
    finish_pass();
    if (!shadow_target(splits))
        return false;
    gpu.shadow_source = -1;
    for (int i = 0; i < NC_MAX_LIGHTS; i++)
    {
        NcLight l = light_table[i];
        if (!l.enabled || l.type != type)
            continue;
        if (type == NC_LIGHT_DIRECTIONAL ? nc_vec3_dot(l.direction, dir) < .999f :
            nc_vec3_length(nc_vec3_sub(l.position, position)) > .05f)
            continue;
        gpu.shadow_source = i;
        break;
    }
    gpu.in_shadow = true;
    sg_pass pass = {.attachments = gpu.shadow_target->attachments};
    pass.action.depth.load_action = SG_LOADACTION_CLEAR;
    pass.action.depth.store_action = SG_STOREACTION_STORE;
    pass.action.depth.clear_value = 1;
    pass.action.stencil.load_action = SG_LOADACTION_DONTCARE;
    sg_begin_pass(&pass);
    set_shadow_tile(0);
    return true;
}

static bool valid_shadow_vectors(NcVec3 position, NcVec3 dir)
{
    return isfinite(position.x) && isfinite(position.y) && isfinite(position.z) &&
           isfinite(nc_vec3_length(dir)) && nc_vec3_length(dir) > 0.00001f;
}

static bool native_begin_cascaded_shadow_pass(NcVec3 dir, NcVec3 center, float extent,
                                              const NcCamera3D *camera, int splits)
{
    if (!camera || !valid_shadow_vectors(center,dir) || !isfinite(extent) || extent <= 0 ||
        !start_shadow(splits,NC_LIGHT_DIRECTIONAL,center,nc_vec3_normalize(dir)))
        return false;
    NcVec3 f = nc_vec3_normalize(nc_vec3_sub(camera->target,camera->position));
    float distance = nc_vec3_length(nc_vec3_sub(camera->position,center));
    float far_z = fmaxf(distance + extent, 1);
    float near_z = 0;
    for (int i = 0; i < splits; i++)
    {
        float end = far_z * powf((float)(i+1)/splits,1.5f);
        float radius = splits == 1 ? extent : fminf(extent, fmaxf(.25f,end));
        NcVec3 focus = splits == 1 || i == splits-1 ? center :
            nc_vec3_add(camera->position,nc_vec3_scale(f,(near_z+end)*.5f));
        gpu.light_view[i] = shadow_viewproj(dir,focus,radius);
        gpu.cascade_ends[i] = end;
        near_z = end;
    }
    return true;
}

static bool native_begin_shadow_pass(NcVec3 direction, NcVec3 center, float extents)
{
    NcCamera3D dummy = {.position=center, .target=nc_vec3_add(center,nc_vec3(0,0,-1))};
    return native_begin_cascaded_shadow_pass(direction,center,extents,&dummy,1);
}

static bool native_next_shadow_cascade(void)
{
    if (!gpu.in_shadow || gpu.slice+1 >= gpu.splits)
        return false;
    native_flush_batch();
    set_shadow_tile(gpu.slice+1);
    return true;
}

static bool perspective_shadow(NcVec3 position, NcVec3 direction, float degrees, float range, NcLightType type)
{
    if (!valid_shadow_vectors(position,direction) || !isfinite(range) || range <= 0 ||
        !(degrees > 1 && degrees < 180) || !start_shadow(1,type,position,direction))
        return false;
    NcVec3 d = nc_vec3_normalize(direction);
    NcVec3 up = fabsf(d.y) > .99f ? nc_vec3(0,0,1) : nc_vec3(0,1,0);
    NcMat4 view = nc_mat4_look_at(position,nc_vec3_add(position,d),up);
    NcMat4 proj = nc_mat4_perspective(degrees,1,range*.05f,range);
    gpu.light_view[0] = nc_mat4_multiply(proj,view);
    return true;
}

static bool native_begin_spot_shadow_pass(NcVec3 position, NcVec3 direction, float angle, float range)
{
    return perspective_shadow(position,direction,angle*(360.f/3.14159265f),range,NC_LIGHT_SPOT);
}
static bool native_begin_point_shadow_pass(NcVec3 position, NcVec3 face, float range)
{
    return perspective_shadow(position,face,90,range,NC_LIGHT_POINT);
}
static void native_end_shadow_pass(float strength)
{
    if (!gpu.in_shadow)
        return;
    native_flush_batch();
    // Close the depth-only pass and arm the sampling state. The next draws
    // compare their light-space depth against the recorded map.
    sg_end_pass();
    gpu.in_shadow = false;
    gpu.shadow_strength = isfinite(strength) ? nc_clamp(strength, 0.f, 1.f) : 0.75f;
    gpu.shadow_target->initialized = true; // load, not clear, on the next entry
}
static bool native_mode3d_active(void)
{
    return renderer3d.active;
}
static NcMat4 native_viewproj(void)
{
    return gpu.view;
}
static NcVec3 native_camera_position(void)
{
    NcVec3 eye = {gpu.lights.eye[0], gpu.lights.eye[1], gpu.lights.eye[2]};
    return eye;
}
static void native_read_pixels_rgba(int x, int y, int w, int h, void *out);
static NcColor native_read_screen_pixel(int x, int y)
{
    NcColor pixel = {0};
    Texture *t = current();
    if (!nc.ready || !t || x < 0 || y < 0 || x >= t->width || y >= t->height)
        return pixel;
#ifdef SOKOL_VULKAN
    native_read_pixels_rgba(x, y, 1, 1, &pixel);
#else
    NcImage shot = nc_load_image_from_screen();
    if (shot.pixels && x < shot.width && y < shot.height)
        pixel = shot.pixels[y * shot.width + x];
    nc_unload_image(shot);
#endif
    return pixel;
}
// GL state snapshot: meaningless on the sokol backend.
static bool native_debug_gl_state(NcGLState *out)
{
    (void)out;
    return false;
}
static int native_read_shadow_depth(float *out, int count)
{
#ifdef SOKOL_VULKAN
    Texture *t = gpu.shadow_target;
    if (!t || !t->initialized || gpu.in_shadow || !out || count < t->width*t->height)
        return 0;
    finish_pass();
    sg_commit();
    gpu.used = 0;
    if (nc_device_read_region(t->image,0,0,t->width,t->height,out))
        return t->width*t->height;
#else
    (void)out;
    (void)count;
#endif
    return 0;
}
static int native_shadow_map_size(void)
{
    return gpu.shadow_target ? gpu.shadow_target->height : 0;
}
static int native_light_count(void)
{
    int count = 0;
    for (int i = 0; i < NC_MAX_LIGHTS; i++)
        count += light_table[i].enabled;
    return count;
}
static NcMat4 view_projection(NcCamera3D camera, bool sky)
{
    int w, h;
    native_target_size(&w, &h);
    NcMat4 view = nc_mat4_look_at(camera.position, camera.target, camera.up);
    if (sky)
        view.m[12] = view.m[13] = view.m[14] = 0;
    return nc_mat4_multiply(nc__projection3d(camera, w > 0 && h > 0 ? (float)w / h : 1), view);
}
static void native_begin_mode3d(NcCamera3D camera)
{
    if (renderer3d.active)
        return;
    native_flush_batch();
    renderer3d.active = true;
    NcVec3 f = nc_vec3_normalize(nc_vec3_sub(camera.target, camera.position));
    gpu.lights.camera_dir[0] = f.x;
    gpu.lights.camera_dir[1] = f.y;
    gpu.lights.camera_dir[2] = f.z;
    renderer3d.billboard_right = nc_vec3_normalize(nc_vec3_cross(f, camera.up));
    renderer3d.billboard_up = nc_vec3_cross(renderer3d.billboard_right, f);
    gpu.lights.eye[0] = camera.position.x;
    gpu.lights.eye[1] = camera.position.y;
    gpu.lights.eye[2] = camera.position.z;
    gpu.view = view_projection(camera, false);
    gpu.state.test = gpu.state.write = true;
}
static void native_end_mode3d(void)
{
    native_flush_batch();
    renderer3d.active = false;
    gpu.state.test = gpu.state.write = gpu.wire = false;
    gpu.state.cull = SG_CULLMODE_NONE;
}
static bool native_draw_skybox(NcCubemap sky, NcCamera3D camera)
{
    Texture *t = lookup(sky.id);
    if (!t || !t->cube)
        return false;
    native_flush_batch();
    sg_bindings b = {0};
    b.vertex_buffers[0].id = renderer3d.cube.vbo;
    b.index_buffer.id = renderer3d.cube.ibo;
    submit((Pipeline){.sky = true, .test = true}, b, renderer3d.cube.index_count, 1,
           view_projection(camera, true), NC_WHITE, sky.id, true);
    return true;
}

#define NC_PRIMITIVE(name) static void native_##name
#define NC_SURFACE(mesh, matrix, id, tint) native_draw_mesh(mesh, matrix, id, tint, true)
#include "nc_primitives.h"

static void native_draw_grid(int slices, float spacing)
{
    if (!renderer3d.active || slices <= 0 || slices > 65536 || !isfinite(spacing) || spacing <= 0)
        return;
    native_flush_batch();
    float half = spacing * slices * 0.5f;
    NcVertex3D *v = calloc((size_t)(slices + 1) * 4, sizeof(*v));
    if (!v)
        return;
    for (int i = 0; i <= slices; i++)
    {
        float p = i * spacing - half;
        NcVertex3D *a = v + 4 * i;
        a[0].x = a[1].x = a[2].z = a[3].z = p;
        a[0].z = a[2].x = -half;
        a[1].z = a[3].x = half;
        for (int j = 0; j < 4; j++)
            a[j].r = a[j].g = a[j].b = a[j].a = 1;
    }
    int count = (slices + 1) * 4;
    sg_bindings b = {0};
    b.vertex_buffers[0] = stream(v, count * sizeof(*v), false);
    b.vertex_buffers[1] = gpu.identity;
    free(v);
    Pipeline key = gpu.state;
    key.lines = true;
    if (b.vertex_buffers[0].id)
        submit(key, b, count, 1, gpu.view, NC_COLOR(90, 90, 102, 255), 0, true);
}
static NcRenderStats native_get_render_stats(void)
{
    native_flush_batch();
    return gpu.stats;
}
static void native_window_hints(void)
{
#ifndef NC_NATIVE
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
#endif
}
static void log_message(const char *tag, uint32_t level, uint32_t item, const char *message, uint32_t line,
                        const char *file, void *user)
{
    (void)tag;
    (void)line;
    (void)file;
    (void)user;
    // Sokol's own noise: harmless on every D3D11 machine we have seen - a
    // Feature Level 0 device still runs the whole pipeline, and UAV slots are
    // not what Nocturny uses; surfacing it as a warning only confuses users.
    if (message && strstr(message, "D3D11 Feature Level 0"))
        return;
    if (level < 3)
    {
        if (message)
            nc_log(level < 2 ? NC_LOG_ERROR : NC_LOG_WARNING, "GPU %u: %s", item, message);
        else
            nc_log(level < 2 ? NC_LOG_ERROR : NC_LOG_WARNING,
                   "GPU %u: (no message text; see the SG_LOGITEM id in sokol_gfx.h)", item);
    }
}
static bool native_init(void)
{
    // The resource table backs the stale-handle tokens (models, meshes,
    // render-texture handles); without it every mint returns 0 and the
    // unload guards silently trust all handles (double-unload = UAF).
    nc__res_init();
    sg_desc desc = {.buffer_pool_size = 8192,
                    .image_pool_size = 4096,
                    .sampler_pool_size = TEXTURES,
                    .pipeline_pool_size = PIPELINES + 8,
                    .view_pool_size = 8192,
                    .uniform_buffer_size = 8 * 1024 * 1024,
                    .logger.func = log_message};
    desc.environment.defaults = (sg_environment_defaults){SG_PIXELFORMAT_BGRA8, SG_PIXELFORMAT_NONE, 1};
    if (!nc_device_open(&desc.environment))
        return false;
    sg_setup(&desc);
    if (!sg_isvalid())
        return false;
    gpu.draw = sg_make_shader(draw_shader_desc(sg_query_backend()));
    gpu.skinned = sg_make_shader(skinned_shader_desc(sg_query_backend()));
    gpu.sky = sg_make_shader(skybox_shader_desc(sg_query_backend()));
    if (sg_query_shader_state(gpu.draw) != SG_RESOURCESTATE_VALID ||
        sg_query_shader_state(gpu.skinned) != SG_RESOURCESTATE_VALID ||
        sg_query_shader_state(gpu.sky) != SG_RESOURCESTATE_VALID)
        return false;
    NcColor white = NC_WHITE;
    gpu.white = native_upload_texture_rgba(&white, 1, 1, NC_FILTER_POINT);
    NcImage faces[6];
    for (int i = 0; i < 6; i++)
        faces[i] = (NcImage){.pixels = &white, .width = 1, .height = 1, .channels = 4};
    gpu.white_cube = native_load_cubemap(faces).id;
    create_shadow_pass(false);
    create_shadow_pass(true);
    NcMat4 identity = nc_mat4_identity();
    gpu.identity.id = native_buffer(&identity, sizeof identity, false);
    memset(light_table,0,sizeof light_table);
    native_set_material(0,.5f,1);
    native_set_ambient_light(NC_COLOR(30, 30, 45, 255));
    native_set_light(0, nc_make_directional_light(nc_vec3(.4f, -1, .3f), NC_WHITE));
    renderer3d.cube = nc_gen_mesh_cube();
    renderer3d.plane = nc_gen_mesh_plane(1);
    renderer3d.sphere = nc_gen_mesh_sphere(24);
    renderer3d.cylinder = nc_gen_mesh_cylinder(24);
    return gpu.white && gpu.identity.id && renderer3d.cube.vbo && renderer3d.plane.vbo &&
           renderer3d.sphere.vbo && renderer3d.cylinder.vbo;
}
static void native_draw2d_begin_frame(void)
{
    finish_pass();
    Texture *t = lookup(gpu.window);
    if ((!t || t->width != nc.fb_width || t->height != nc.fb_height) && nc.fb_width > 0 && nc.fb_height > 0)
    {
        release_texture(gpu.window);
        gpu.window = native_load_render_texture_msaa(nc.fb_width, nc.fb_height, nc.gpu_samples).id;
        if (!gpu.window)
        {
            nc_log(NC_LOG_ERROR, "GPU window target allocation failed");
            nc.should_close = true;
        }
    }
    gpu.state = (Pipeline){0};
    gpu.wire = renderer3d.active = false;
    gpu.skin = gpu.effect = 0;
    reset_projection();
    native_set_blend_mode(NC_BLEND_ALPHA);
    gpu.stats = (NcRenderStats){0};
}
void nc__gpu_present(void)
{
    finish_pass();
    Texture *window = lookup(gpu.window);
    if (window && !window->initialized)
    {
        native_clear(NC_BLACK);
        finish_pass();
    }
    sg_pass pass = {.swapchain = {.width = nc.fb_width,
                                  .height = nc.fb_height,
                                  .color_format = SG_PIXELFORMAT_BGRA8,
                                  .depth_format = SG_PIXELFORMAT_NONE,
                                  .sample_count = 1}};
    bool acquired = gpu.window && nc.fb_width > 0 && nc.fb_height > 0 && nc_device_acquire(&pass.swapchain);
    if (acquired)
    {
        sg_begin_pass(&pass);
        sg_bindings b = {0};
        b.vertex_buffers[0].id = renderer3d.plane.vbo;
        b.index_buffer.id = renderer3d.plane.ibo;
        b.vertex_buffers[1] = gpu.identity;
        NcMat4 quad = {{1, 0, 0, 0, 0, 0, 0, 0, 0, -1, 0, 0, 0, 0, 0, 1}};
        submit((Pipeline){.screen = true}, b, renderer3d.plane.index_count, 1, quad, NC_WHITE, gpu.window,
               true);
        sg_end_pass();
    }
    sg_commit();
    gpu.used = 0;
    if (acquired)
        nc_device_present();
}
static void native_shutdown(void)
{
    if (sg_isvalid())
    {
        finish_pass();
        while (gpu.edges)
            release_edges(&gpu.edges);
        sg_shutdown();
    }
    free(gpu.streams);
    gpu.streams = NULL;
    gpu.stream_capacity = 0;
    nc_device_close();
    memset(&gpu, 0, sizeof gpu);
    renderer3d = (Primitives){0};
}

static void native_read_pixels_rgba(int x, int y, int w, int h, void *out)
{
    if (!out || w < 1 || h < 1)
        return;
    finish_pass();
#ifdef SOKOL_VULKAN
    // The staging copy uses its own submission. Make earlier draws and
    // MSAA resolves visible to it even during an offscreen pass.
    sg_commit();
    gpu.used = 0;
#endif
    Texture *t = current();
    bool ok = t && t->initialized && x >= 0 && y >= 0 && x <= t->width - w && y <= t->height - h;
#ifdef SOKOL_VULKAN
    ok = ok && nc_device_read_region(t->image, x, y, w, h, out);
#else
    ok = ok && !x && !y && w == t->width && h == t->height && nc_device_read(t->image, w, h, out);
#endif
    if (!ok)
    {
        memset(out, 0, (size_t)w * h * 4);
        nc_log(NC_LOG_ERROR, "GPU readback failed");
    }
}

// Native shaders use the same vertex layout and binding numbers as draw.glsl.
// Vulkan accepts SPIR-V files, Metal and D3D11 accept native source text.
static sg_shader compile_native(const char *vs, size_t vn, const char *fs, size_t fn)
{
    sg_shader_desc d = *draw_shader_desc(sg_query_backend());
    sg_shader_function *stages[] = {&d.vertex_func, &d.fragment_func};
    const char *code[] = {vs, fs};
    size_t sizes[] = {vn, fn};
    for (int i = 0; i < 2; i++)
    {
        if (!code[i])
            continue;
        if (!sizes[i])
            return (sg_shader){0};
        if (sg_query_backend() == SG_BACKEND_VULKAN)
        {
            uint32_t magic;
            if (sizes[i] < 20 || sizes[i] % 4)
                return (sg_shader){0};
            memcpy(&magic, code[i], 4);
            if (magic != 0x07230203)
                return (sg_shader){0};
            stages[i]->bytecode = (sg_range){code[i], sizes[i]};
        }
        else
            stages[i]->source = code[i];
    }
    // The generated descriptor already includes the environment cubemap.
    sg_shader shader = sg_make_shader(&d);
    if (sg_query_shader_state(shader) == SG_RESOURCESTATE_VALID)
        return shader;
    sg_destroy_shader(shader);
    return (sg_shader){0};
}
static char *read_stage(const char *file, size_t *size)
{
    if (!file)
        return NULL;
    int n = 0;
    unsigned char *data = nc__read_file(file, &n);
    if (!data)
        return NULL;
    char *text = realloc(data, (size_t)n + 1);
    if (!text)
    {
        free(data);
        return NULL;
    }
    text[n] = 0;
    *size = n;
    return text;
}
#ifdef NC_SHADERC
#include "glsl.h"
#endif
static sg_shader compile_files(const char *vp, const char *fp, Program *layout)
{
    size_t vn = 0, fn = 0;
    char *vs = read_stage(vp, &vn), *fs = read_stage(fp, &fn);
    sg_shader result = {0};
    if ((!vp || vs) && (!fp || fs))
    {
#ifdef NC_SHADERC
        if ((!vs || !memchr(vs, 0, vn)) && (!fs || !memchr(fs, 0, fn)))
            result = compile_glsl(vs, fs, layout);
        else
#else
        (void)layout;
#endif
            result = compile_native(vs, vn, fs, fn);
    }
    free(vs);
    free(fs);
    return result;
}
static NcShader register_shader(sg_shader handle, const char *vp, const char *fp, const Program *layout)
{
    if (!handle.id)
        return (NcShader){0};
    for (unsigned i = 5; i < 64; i++)
    {
        Program *p = &gpu.programs[i];
        if (p->handle.id)
            continue;
        if (layout)
            *p = *layout;
        p->handle = handle;
        if (vp)
            strcpy(p->vertex, vp);
        if (fp)
            strcpy(p->fragment, fp);
        return (NcShader){i};
    }
    sg_destroy_shader(handle);
    return (NcShader){0};
}
static NcShader native_load_shader(const char *vp, const char *fp)
{
    if (!nc.ready || (!vp && !fp) || (vp && strlen(vp) >= 1024) || (fp && strlen(fp) >= 1024))
        return (NcShader){0};
    Program layout = {0};
    sg_shader handle = compile_files(vp, fp, &layout);
    return register_shader(handle, vp, fp, &layout);
}
NcShader nc__gpu_shader(const char *vs, size_t vn, const char *fs, size_t fn)
{
    return register_shader(compile_native(vs, vn, fs, fn), NULL, NULL, NULL);
}
static NcShader native_load_shader_from_string(const char *vs, const char *fs)
{
    if (!nc.ready || (!vs && !fs))
        return (NcShader){0};
    if (sg_query_backend() == SG_BACKEND_VULKAN)
    {
#ifdef NC_SHADERC
        Program layout = {0};
        sg_shader handle = compile_glsl(vs, fs, &layout);
        return register_shader(handle, NULL, NULL, &layout);
#else
        nc_log(NC_LOG_WARNING, "Vulkan GLSL needs shaderc, or load compiled SPIR-V files");
        return (NcShader){0};
#endif
    }
    return nc__gpu_shader(vs, vs ? strlen(vs) : 0, fs, fs ? strlen(fs) : 0);
}
static Program *program(NcShader s)
{
    return s.id >= 5 && s.id < 64 && gpu.programs[s.id].handle.id ? &gpu.programs[s.id] : NULL;
}
static void drop_program(Program *p)
{
    finish_pass();
    for (int i = 0; i < gpu.count;)
    {
        if (gpu.keys[i].program != p->handle.id)
        {
            i++;
            continue;
        }
        sg_destroy_pipeline(gpu.pipelines[i]);
        gpu.count--;
        gpu.pipelines[i] = gpu.pipelines[gpu.count];
        gpu.keys[i] = gpu.keys[gpu.count];
    }
    sg_destroy_shader(p->handle);
}
static bool native_reload_shader(NcShader s)
{
    Program *p = program(s);
    if (!p || (!p->vertex[0] && !p->fragment[0]))
        return false;
    Program layout = {0};
    sg_shader next = compile_files(p->vertex[0] ? p->vertex : NULL, p->fragment[0] ? p->fragment : NULL, &layout);
    if (!next.id)
        return false;
    drop_program(p);
    p->handle = next;
#ifdef NC_SHADERC
    p->slots = layout.slots;
    memcpy(p->names, layout.names, sizeof p->names);
#endif
    return true;
}
static void native_unload_shader(NcShader s)
{
    if (s.id == gpu.effect)
    {
        native_flush_batch();
        gpu.effect = 0;
    }
    Program *p = program(s);
    if (p)
    {
        drop_program(p);
        *p = (Program){0};
    }
}
static int native_get_shader_location(NcShader s, const char *name)
{
    if (!program(s) || !name)
        return -1;
#ifdef NC_SHADERC
    Program *p = program(s);
    for (int i = 0; i < p->slots; i++)
        if (p->names[i][0] && !strcmp(name, p->names[i]))
            return i;
#endif
    if (!strcmp(name, "uCube"))
        return 21;
    if (!strcmp(name, "uTexelSize"))
        return 20;
    if (name[0] != 'u' || name[1] < '0' || name[1] > '9')
        return -1;
    char *end;
    long n = strtol(name + 1, &end, 10);
    return !*end && n >= 0 && n <= 20 ? (int)n : -1;
}
static void uniform_data(NcShader s, int loc, const void *data, int count)
{
    Program *p = program(s);
    if (!p || !data || loc < 0 || loc > 20 || count <= 0 || count > 4 * (21 - loc))
        return;
    if (gpu.effect == s.id)
        native_flush_batch();
    memcpy((unsigned char *)&p->values + 16 * loc, data, 4 * count);
}
static void native_set_shader_value(NcShader s, int loc, const float *v, int n)
{
    if (n <= 4)
        uniform_data(s, loc, v, n);
}
static void native_set_shader_value_int(NcShader s, int loc, const int *v, int n)
{
    if (n <= 4)
        uniform_data(s, loc, v, n);
}
static void native_set_shader_value_matrix(NcShader s, int loc, NcMat4 m)
{
    uniform_data(s, loc, m.m, 16);
}
static bool native_set_shader_cubemap(NcShader s, int loc, NcCubemap cube)
{
    Program *p = program(s);
    Texture *t = lookup(cube.id);
    if (!p || loc != 21 || !t || !t->cube)
        return false;
    native_flush_batch();
    p->cube = cube.id;
    return true;
}
bool nc__effect_allowed(unsigned first, unsigned second)
{
    Texture *target = current(), *src = lookup(first), *aux = lookup(second);
    return !gpu.effect && target && src && src != target && first != target->depth_id &&
           (!second || (aux && aux != target && second != target->depth_id));
}

static void native_begin_shader_mode(NcShader s)
{
    if (!s.id || gpu.effect || (s.id > 4 && !program(s)))
        return;
    native_flush_batch();
    gpu.effect = s.id;
}
static void native_end_shader_mode(void)
{
    native_flush_batch();
    gpu.effect = 0;
}
static bool native_draw_fullscreen_pass(NcTexture tex, NcShader s)
{
    Texture *target = current();
    if (!nc.ready || renderer3d.active || gpu.effect || !lookup(tex.id) || !target ||
        tex.id == gpu.target || tex.id == target->depth_id)
        return false;
    native_begin_shader_mode(s);
    if (!gpu.effect)
        return false;
    NcMat4 saved = gpu.projection;
    sg_blend_state blend = gpu.state.blend;
    gpu.state.blend.enabled = false;
    gpu.projection = gpu.base;
    int w, h;
    if (!native_target_size(&w, &h))
    {
        w = nc.window_width;
        h = nc.window_height;
    }
    float step[2] = {1.f / tex.width, 1.f / tex.height};
    native_set_shader_value(s, native_get_shader_location(s, "uTexelSize"), step, 2);
    nc_draw_texture_pro(tex, (NcRect){0, 0, tex.width, tex.height}, (NcRect){0, 0, w, h}, nc_vec2(0, 0), 0,
                        NC_WHITE);
    native_end_shader_mode();
    gpu.projection = saved;
    gpu.state.blend = blend;
    return true;
}
// Completeness guard: every operation in nc_gfx_api.h gets an extern
// declaration here, and nc__native_ops[] references each native_* symbol.
// An op added without a native implementation then fails either here
// (undeclared identifier - a typo'd or renamed stub) or at link time of ANY
// binary (missing native_##field definition), instead of passing silently
// through a static-library archive. New ops come with a real
// implementation or an explicit stub (see native_begin_shadow_pass) in the
// same commit that adds them.
#define NC_QUERY(type, field, name, params, args) extern type native_##field params;
#define NC_CMD(field, name, params, args) NC_QUERY(void, field, name, params, args)
#include "nc_gfx_api.h"
#undef NC_CMD
#undef NC_QUERY

// Referenced by nc__driver_complete() below so the array is emitted and
// every symbol must resolve at link time.
static const void *const nc__native_ops[] = {
#define NC_QUERY(type, field, name, params, args) (const void *)native_##field,
#define NC_CMD(field, name, params, args) NC_QUERY(void, field, name, params, args)
#include "nc_gfx_api.h"
#undef NC_CMD
#undef NC_QUERY
};

bool nc__driver_complete(void)
{
    return nc__native_ops[0] != NULL; // every entry linked or none did
}

const NcGfxDriver nc__custom_driver = {
#define NC_QUERY(type, field, name, params, args) .field = native_##field,
#define NC_CMD(field, name, params, args) NC_QUERY(void, field, name, params, args)
#include "nc_gfx_api.h"
#undef NC_CMD
#undef NC_QUERY
};
