/*
    nc_draw2d.c - batched 2D renderer core

    Everything 2D (shapes, textures, sprites, text) goes through one dynamic
    vertex buffer and one shader, so a frame with thousands of draw calls is
    only a handful of GL calls. The batch flushes when the texture, the
    transform or the render state changes, or when it fills up.

    Coordinate system: (0,0) is the window's top-left corner, y grows down.
    A camera (nc_begin_mode2d) transforms world -> screen on top of that.
*/

#include "nc_internal.h"
#include "nc_gl.h"

#include <math.h>
#include <string.h>

//----------------------------------------------------------------------------------
// Shaders (GLSL 120: runs on every desktop GL from 2.1 to current)
//----------------------------------------------------------------------------------

static const char *NC_SHADER_2D_VS =
    "attribute vec2 aPos;     \n"
    "attribute vec4 aColor;   \n"
    "attribute vec2 aUV;      \n"
    "uniform mat4 uMvp;       \n"
    "varying vec4 vColor;     \n"
    "varying vec2 vUV;        \n"
    "void main()              \n"
    "{                        \n"
    "    vColor = aColor;     \n"
    "    vUV = aUV;           \n"
    "    gl_Position = uMvp * vec4(aPos, 0.0, 1.0); \n"
    "}                        \n";

static const char *NC_SHADER_2D_FS =
    "varying vec4 vColor;     \n"
    "varying vec2 vUV;        \n"
    "uniform sampler2D uTexture;\n"
    "void main()              \n"
    "{                        \n"
    "    gl_FragColor = texture2D(uTexture, vUV) * vColor; \n"
    "}                        \n";

//----------------------------------------------------------------------------------
// Batch storage
//----------------------------------------------------------------------------------

#define NC_BATCH_MAX_QUADS  4096
#define NC_BATCH_MAX_VERTS  (NC_BATCH_MAX_QUADS * 4)
#define NC_BATCH_MAX_INDEX  (NC_BATCH_MAX_QUADS * 6)

typedef struct NcBatch2D {
    NcVertex2D verts[NC_BATCH_MAX_VERTS];
    uint16_t indices[NC_BATCH_MAX_INDEX];
    int vert_count;
    int index_count;

    unsigned int texture;   // texture the current batch is drawn with
    NcMat4 matrix;          // transform the current batch is drawn with
} NcBatch2D;

static NcBatch2D batch;

// GL objects.
static unsigned int shader2d = 0;
static int loc_mvp = -1;
static int loc_texture = -1;
static unsigned int vbo = 0;
static unsigned int ibo = 0;
static NcTexture white_tex = {0};

// Custom shader mode (nc_begin_shader_mode): when set, the batch flushes
// with this program instead of the built-in one, using its own uMvp /
// uTexture locations.
static unsigned int batch_shader_override = 0;
static int override_loc_mvp = -1;
static int override_loc_texture = -1;

static NcMat4 default_matrix;     // window-space projection, no camera
static bool scissor_on = false;
static bool warned_2d_in_3d = false;

// Render statistics; filled by the flush below and the 3D mesh draws,
// reset by nc__draw2d_begin_frame.
NcRenderStats nc__stats = {0};

void nc__stats_reset(void)
{
    memset(&nc__stats, 0, sizeof(nc__stats));
}

void nc__draw2d_set_shader_override(unsigned int program, int mvp, int texture)
{
    if (program != batch_shader_override)
        nc__stats.state_changes++;
    batch_shader_override = program;
    override_loc_mvp = mvp;
    override_loc_texture = texture;
}

void nc__draw2d_set_default_size(int width, int height, bool offscreen)
{
    // Same job nc__draw2d_begin_frame does for the window, but for an
    // offscreen target size. Offscreen storage is bottom-up in GL, so the
    // projection flips: what the user draws at the top of the target ends
    // up at v=0, and the target texture draws like any other texture.
    // nc__set_batch_matrix flushes: the queued batch still belongs to the
    // previous projection.
    if (offscreen)
        default_matrix = nc_mat4_ortho(0.0f, (float)width, 0.0f, (float)height, -1.0f, 1.0f);
    else
        default_matrix = nc_mat4_ortho(0.0f, (float)width, (float)height, 0.0f, -1.0f, 1.0f);
    nc__set_batch_matrix(&default_matrix);
}

// Re-bind the 2D vertex attributes to the shared 2D VBO. The 3D pipeline
// uses different attribute layouts, so it must rebind them on mode switch.
void nc__bind_2d_attributes(void)
{
    nc_gl.BindBuffer(GL_ARRAY_BUFFER, vbo);
    // Attribute slots are the engine-wide contract bound in
    // nc__gl_compile_shaders(): aPos=0, aNormal=1, aUV=2, aColor=3.
    nc_gl.EnableVertexAttribArray(0); // aPos
    nc_gl.VertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(NcVertex2D), (void *)0);
    nc_gl.EnableVertexAttribArray(2); // aUV
    nc_gl.VertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, sizeof(NcVertex2D), (void *)(6 * sizeof(float)));
    nc_gl.EnableVertexAttribArray(3); // aColor
    nc_gl.VertexAttribPointer(3, 4, GL_FLOAT, GL_FALSE, sizeof(NcVertex2D), (void *)(2 * sizeof(float)));
    nc_gl.DisableVertexAttribArray(1); // aNormal, used by the 3D layout only
}

//----------------------------------------------------------------------------------
// Vertex helpers
//----------------------------------------------------------------------------------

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

static void nc__apply_blend(NcBlendMode mode)
{
    switch (mode)
    {
    case NC_BLEND_ADD:
        nc_gl.Enable(GL_BLEND);
        nc_gl.BlendEquation(GL_FUNC_ADD);
        nc_gl.BlendFunc(GL_SRC_ALPHA, GL_ONE);
        break;
    case NC_BLEND_MULTIPLY:
        nc_gl.Enable(GL_BLEND);
        nc_gl.BlendEquation(GL_FUNC_ADD);
        nc_gl.BlendFunc(GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA);
        break;
    case NC_BLEND_PREMULTIPLIED:
        nc_gl.Enable(GL_BLEND);
        nc_gl.BlendEquation(GL_FUNC_ADD);
        nc_gl.BlendFunc(GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
        break;
    case NC_BLEND_SUBTRACT:
        nc_gl.Enable(GL_BLEND);
        nc_gl.BlendEquation(GL_FUNC_REVERSE_SUBTRACT);
        nc_gl.BlendFunc(GL_SRC_ALPHA, GL_ONE);
        break;
    case NC_BLEND_NONE:
        nc_gl.Disable(GL_BLEND);
        break;
    case NC_BLEND_ALPHA:
    default:
        nc_gl.Enable(GL_BLEND);
        nc_gl.BlendEquation(GL_FUNC_ADD);
        nc_gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
        break;
    }
}

// Apply state changes; blend mode is immediate (flush first), texture and
// matrix changes are recorded (flush happens when they actually differ).
static void nc__batch_set_texture(unsigned int texture)
{
    if (texture == 0)
        texture = white_tex.id;
    if (texture != batch.texture)
    {
        nc__stats.state_changes++;
        nc__flush_batch();
        batch.texture = texture;
    }
}

void nc__set_batch_matrix(const NcMat4 *matrix)
{
    if (memcmp(&batch.matrix, matrix, sizeof(NcMat4)) != 0)
    {
        nc__stats.state_changes++;
        nc__flush_batch();
        batch.matrix = *matrix;
    }
}

//----------------------------------------------------------------------------------
// Flush
//----------------------------------------------------------------------------------

void nc__flush_batch(void)
{
    nc__flush_mesh_batch();
    if (batch.index_count == 0)
        return;

    // Vertex data: positions/colors/uvs interleaved.
    nc_gl.BindBuffer(GL_ARRAY_BUFFER, vbo);
    nc_gl.BufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(batch.vert_count * sizeof(NcVertex2D)), batch.verts);
    nc_gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    nc_gl.BufferSubData(GL_ELEMENT_ARRAY_BUFFER, 0,
                        (GLsizeiptr)(batch.index_count * sizeof(uint16_t)), batch.indices);

    unsigned int program = (batch_shader_override != 0) ? batch_shader_override : shader2d;
    int mvp = (batch_shader_override != 0) ? override_loc_mvp : loc_mvp;
    int texture = (batch_shader_override != 0) ? override_loc_texture : loc_texture;
    nc_gl.UseProgram(program);
    nc_gl.UniformMatrix4fv(mvp, 1, GL_FALSE, batch.matrix.m);
    nc_gl.Uniform1i(texture, 0);

    nc_gl.BindTexture(GL_TEXTURE_2D, batch.texture); // active unit is 0

    nc_gl.DrawElements(GL_TRIANGLES, batch.index_count, GL_UNSIGNED_SHORT, NULL);

    nc__stats.draw_calls++;
    nc__stats.triangles += batch.index_count / 3;
    nc__stats.vertices += batch.vert_count;

    batch.vert_count = 0;
    batch.index_count = 0;
}

//----------------------------------------------------------------------------------
// Batch primitives
//----------------------------------------------------------------------------------

void nc__batch_quad(unsigned int texture, const NcVertex2D v[4])
{
    if (!nc.ready)
        return;
    if (nc__mode3d_active())
    {
        // 2D draws have no defined matrix inside a mode3d block; end the
        // block before drawing HUD/text (order: 3D world first, then 2D).
        if (!warned_2d_in_3d)
        {
            nc_log(NC_LOG_WARNING,
                   "2D drawing inside mode3d is dropped; call nc_end_mode3d first");
            warned_2d_in_3d = true;
        }
        return;
    }
    nc__batch_set_texture(texture);
    if (batch.vert_count + 4 > NC_BATCH_MAX_VERTS || batch.index_count + 6 > NC_BATCH_MAX_INDEX)
        nc__flush_batch();

    memcpy(&batch.verts[batch.vert_count], v, 4 * sizeof(NcVertex2D));
    uint16_t base = (uint16_t)batch.vert_count;
    uint16_t *ix = &batch.indices[batch.index_count];
    ix[0] = base + 0;
    ix[1] = base + 1;
    ix[2] = base + 2;
    ix[3] = base + 2;
    ix[4] = base + 3;
    ix[5] = base + 0;
    batch.vert_count += 4;
    batch.index_count += 6;
}

void nc__batch_triangle(unsigned int texture, const NcVertex2D v[3])
{
    if (!nc.ready)
        return;
    if (nc__mode3d_active())
    {
        if (!warned_2d_in_3d)
        {
            nc_log(NC_LOG_WARNING,
                   "2D drawing inside mode3d is dropped; call nc_end_mode3d first");
            warned_2d_in_3d = true;
        }
        return;
    }
    nc__batch_set_texture(texture);
    if (batch.vert_count + 3 > NC_BATCH_MAX_VERTS || batch.index_count + 3 > NC_BATCH_MAX_INDEX)
        nc__flush_batch();

    memcpy(&batch.verts[batch.vert_count], v, 3 * sizeof(NcVertex2D));
    uint16_t base = (uint16_t)batch.vert_count;
    uint16_t *ix = &batch.indices[batch.index_count];
    ix[0] = base + 0;
    ix[1] = base + 1;
    ix[2] = base + 2;
    batch.vert_count += 3;
    batch.index_count += 3;
}

NcTexture nc__white_texture(void)
{
    return white_tex;
}

//----------------------------------------------------------------------------------
// Lifecycle
//----------------------------------------------------------------------------------

bool nc__draw2d_init(void)
{
    // Shader program.
    shader2d = nc__gl_compile_shaders(NC_SHADER_2D_VS, NC_SHADER_2D_FS, "shader2d");
    if (shader2d == 0)
    {
        nc_log(NC_LOG_ERROR, "2D renderer init failed; drawing will not work");
        return false;
    }
    loc_mvp = nc_gl.GetUniformLocation(shader2d, "uMvp");
    loc_texture = nc_gl.GetUniformLocation(shader2d, "uTexture");

    // Pre-filled index patterns are built per quad at append time; only the
    // buffers themselves are allocated here.
    nc_gl.GenBuffers(1, &vbo);
    nc_gl.BindBuffer(GL_ARRAY_BUFFER, vbo);
    nc_gl.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(NC_BATCH_MAX_VERTS * sizeof(NcVertex2D)),
                     NULL, GL_DYNAMIC_DRAW);
    nc_gl.GenBuffers(1, &ibo);
    nc_gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, ibo);
    nc_gl.BufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(NC_BATCH_MAX_INDEX * sizeof(uint16_t)),
                     NULL, GL_DYNAMIC_DRAW);

    // Vertex attributes for the 2D format (bound to the VBO above).
    nc__bind_2d_attributes();

    // 2D state: no depth, no culling, alpha blending on.
    nc_gl.Disable(GL_DEPTH_TEST);
    nc_gl.Disable(GL_CULL_FACE);
    nc_gl.Enable(GL_BLEND);
    nc_gl.BlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    // 1x1 white pixel so shapes can reuse the textured pipeline.
    unsigned int px[4] = { 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF, 0xFFFFFFFF };
    white_tex.id = nc__upload_texture_rgba(px, 1, 1, NC_FILTER_LINEAR);
    white_tex.width = 1;
    white_tex.height = 1;
    white_tex.mipmaps = 1;
    white_tex.format = NC_PIXELFORMAT_RGBA8;

    batch.texture = white_tex.id;
    batch.matrix = nc_mat4_identity();
    default_matrix = nc_mat4_identity();
    return true;
}

void nc__draw2d_shutdown(void)
{
    if (white_tex.id != 0)
        nc_gl.DeleteTextures(1, &white_tex.id);
    memset(&white_tex, 0, sizeof(white_tex));

    if (vbo != 0)
        nc_gl.DeleteBuffers(1, &vbo);
    if (ibo != 0)
        nc_gl.DeleteBuffers(1, &ibo);
    if (shader2d != 0)
        nc_gl.DeleteProgram(shader2d);
    vbo = ibo = shader2d = 0;
    batch_shader_override = 0;
    scissor_on = false;
}

void nc__draw2d_begin_frame(void)
{
    // A texture mode left open by the previous frame would send every
    // later draw to a hidden target; close it like scissor below.
    if (nc__texture_mode_active())
    {
        nc_log(NC_LOG_WARNING, "texture mode was left open; drawing returned to the window");
        nc_end_texture_mode();
    }

    // New frame, fresh statistics (read the previous frame's numbers after
    // nc_end_drawing via nc_get_render_stats()).
    nc__stats_reset();

    // The projection covers the window in screen coordinates; the GL
    // viewport covers the framebuffer, so HiDPI scaling works out.
    default_matrix = nc_mat4_ortho(0.0f, (float)nc.window_width,
                                   (float)nc.window_height, 0.0f, -1.0f, 1.0f);
    nc__set_batch_matrix(&default_matrix);

    nc_gl.Viewport(0, 0, nc.fb_width, nc.fb_height);
    nc__apply_blend(NC_BLEND_ALPHA);
    nc_gl.Disable(GL_STENCIL_TEST);

    if (scissor_on)
    {
        scissor_on = false;
        nc_gl.Disable(GL_SCISSOR_TEST);
    }
}

//----------------------------------------------------------------------------------
// Blend mode + scissor (public API)
//----------------------------------------------------------------------------------

void nc_set_blend_mode(NcBlendMode mode)
{
    if (!nc.ready)
        return;
    nc__flush_batch();
    nc__apply_blend(mode);
}

void nc_set_blend_custom(NcBlendFactor source, NcBlendFactor destination, NcBlendEquation equation)
{
    static const GLenum factors[] = {
        GL_ZERO, GL_ONE, GL_SRC_COLOR, GL_ONE_MINUS_SRC_COLOR,
        GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA, GL_DST_COLOR, GL_ONE_MINUS_DST_COLOR,
        GL_DST_ALPHA, GL_ONE_MINUS_DST_ALPHA
    };
    static const GLenum equations[] = {
        GL_FUNC_ADD, GL_FUNC_SUBTRACT, GL_FUNC_REVERSE_SUBTRACT
    };
    if (!nc.ready || (unsigned)source > NC_FACTOR_ONE_MINUS_DST_ALPHA ||
        (unsigned)destination > NC_FACTOR_ONE_MINUS_DST_ALPHA ||
        (unsigned)equation > NC_EQUATION_REVERSE_SUBTRACT)
        return;

    nc__flush_batch();
    nc_gl.Enable(GL_BLEND);
    nc_gl.BlendFunc(factors[source], factors[destination]);
    nc_gl.BlendEquation(equations[equation]);
}

static void nc__scissor(int x, int y, int width, int height)
{
    // Offscreen targets are addressed 1:1 in target pixels; the window
    // path converts window coordinates to framebuffer pixels (HiDPI).
    int target_width, target_height;
    bool offscreen = nc__target_size(&target_width, &target_height);
    double sx = !offscreen && nc.window_width > 0 ? (double)target_width / nc.window_width : 1;
    double sy = !offscreen && nc.window_height > 0 ? (double)target_height / nc.window_height : 1;

    // Round shared edges identically at fractional DPI. Clip before integer
    // conversion so even very large or reversed rectangles stay in range.
    double x2 = (double)x + width, y2 = (double)y + height;
    int gx = (int)round(fmin(target_width, fmax(0, fmin(x, x2)*sx)));
    int gy = (int)round(fmin(target_height, fmax(0, fmin(y, y2)*sy)));
    int gw = (int)round(fmin(target_width, fmax(0, fmax(x, x2)*sx))) - gx;
    int gh = (int)round(fmin(target_height, fmax(0, fmax(y, y2)*sy))) - gy;
    nc_gl.Enable(GL_SCISSOR_TEST);
    // GL scissor origin is bottom-left. The window path flips y; offscreen
    // targets already draw with a flipped projection, so no flip here.
    if (offscreen)
        nc_gl.Scissor(gx, gy, gw, gh);
    else
        nc_gl.Scissor(gx, target_height - gy - gh, gw, gh);
}

void nc_begin_scissor(int x, int y, int width, int height)
{
    if (!nc.ready)
        return;
    nc__flush_batch();
    scissor_on = true;
    nc__scissor(x, y, width, height);
}

void nc_end_scissor(void)
{
    if (!nc.ready || !scissor_on)
        return;
    nc__flush_batch();
    scissor_on = false;
    nc_gl.Disable(GL_SCISSOR_TEST);
}

//----------------------------------------------------------------------------------
// Textures and sprites (public API)
//----------------------------------------------------------------------------------

// Workhorse: draws a texture sub-rect onto a destination rect, rotated around
// `pivot` (destination pixels, relative to dest top-left). Negative dest
// width/height mirror the image. src with size 0 = whole texture.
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

void nc__draw_fullscreen_quad(NcTexture source, int width, int height)
{
    NcMat4 saved = batch.matrix;
    nc__set_batch_matrix(&default_matrix);
    NcRect dst = { 0, 0, (float)width, (float)height };
    nc_draw_texture_pro(source, (NcRect){0}, dst, (NcVec2){0}, 0, NC_WHITE);
    nc__flush_batch();
    nc__set_batch_matrix(&saved);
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

//----------------------------------------------------------------------------------
// Camera2D (public API)
//----------------------------------------------------------------------------------

void nc_begin_mode2d(NcCamera2D camera)
{
    if (!nc.ready)
        return;

    // screen = offset + rotate(-camera.rotation) * zoom * (world - target).
    // The base is the current default projection, so the camera works the
    // same on the window and inside a render-texture target.
    NcMat4 m = default_matrix;
    m = nc_mat4_multiply(m, nc_mat4_translate(camera.offset.x, camera.offset.y, 0.0f));
    m = nc_mat4_multiply(m, nc_mat4_rotate_z(-camera.rotation));
    m = nc_mat4_multiply(m, nc_mat4_scale(camera.zoom, camera.zoom, 1.0f));
    m = nc_mat4_multiply(m, nc_mat4_translate(-camera.target.x, -camera.target.y, 0.0f));
    nc__set_batch_matrix(&m);
}

void nc_end_mode2d(void)
{
    if (!nc.ready)
        return;
    nc__set_batch_matrix(&default_matrix);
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
