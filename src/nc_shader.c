/*
    nc_shader.c - custom shaders, offscreen render targets, render stats

    Shader mode swaps the 2D batch's program for a user shader. Custom
    shaders see the same vertex layout as the built-in pipeline (see the
    contract in nocturne.h), so nc_begin_shader_mode() works for every 2D
    draw call: shapes, textures, sprites, text.

    Render textures are framebuffer objects with a color and a sampleable
    depth texture. While a target is active the whole drawing API renders
    into it; the window is restored on nc_end_texture_mode().

    Render stats count what the GPU actually sees: one GL draw call per
    batch flush plus one per 3D mesh draw, with the triangles and vertices
    submitted, and how often state changes forced a flush.
*/

#include "nc_internal.h"
#include "nc_gl.h"

#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>

// Shader hot reload is a debug-build feature: recompiling shaders when
// their files change is too useful to gate behind a flag, but release
// builds (and anyone who wants determinism) can turn it off with
// -DNDEBUG or -DNC_NO_SHADER_HOT_RELOAD.
#if !defined(NDEBUG) && !defined(NC_NO_SHADER_HOT_RELOAD)
#define NC_SHADER_HOT_RELOAD 1
#endif

//----------------------------------------------------------------------------------
// Shader registry
//----------------------------------------------------------------------------------
// NcShader.id is an index into this table (0 = null shader), not the GL
// program name. That is what makes hot reload transparent: reloading
// builds a new GL program, the handle the game holds never changes.

#define NC_SHADER_MAX 128

typedef struct NcShaderInfo {
    bool used;
    unsigned int program;     // GL program name; changes on reload
    char *vs_path;            // owned; NULL for string-loaded shaders
    char *fs_path;
    long vs_mtime;            // file mtime when loaded/reloaded; 0 unknown
    long fs_mtime;
    int loc_mvp;              // cached 2D pipeline uniforms (-1 = absent)
    int loc_texture;
} NcShaderInfo;

static NcShaderInfo shader_registry[NC_SHADER_MAX];

// True between nc_begin_shader_mode / nc_end_shader_mode.
static bool shader_mode_active = false;

static NcShaderInfo *nc__shader_slot(NcShader shader)
{
    if (shader.id == 0 || shader.id > NC_SHADER_MAX || !shader_registry[shader.id - 1].used)
        return NULL;
    return &shader_registry[shader.id - 1];
}

static long nc__file_mtime(const char *path)
{
    struct stat st;
    if (path == NULL || stat(path, &st) != 0)
        return 0;
    return (long)st.st_mtime;
}

static char *nc__dup(const char *s)
{
    if (s == NULL)
        return NULL;
    size_t len = strlen(s) + 1;
    char *out = (char *)malloc(len);
    if (out != NULL)
        memcpy(out, s, len);
    return out;
}

// The active offscreen render target (render-textures section below).
static struct {
    unsigned int fbo; // 0 = drawing goes to the window
    int width;
    int height;
} rt = { 0, 0, 0 };

// Called by nc_open_window / nc_close_window: a new GL context means old
// program names are meaningless, and the render-target state belongs to
// the (dead) framebuffer. User-held handles simply stop resolving.
void nc__shader_init(void)
{
    for (int i = 0; i < NC_SHADER_MAX; i++)
    {
        free(shader_registry[i].vs_path);
        free(shader_registry[i].fs_path);
    }
    memset(shader_registry, 0, sizeof(shader_registry));
    memset(&rt, 0, sizeof(rt));
}

void nc__shader_shutdown(void)
{
    nc__shader_init();
}

// Register a compiled program. Returns the handle (id 0 = failure).
static NcShader nc__shader_register(unsigned int program, const char *vs_path, const char *fs_path)
{
    for (int i = 0; i < NC_SHADER_MAX; i++)
    {
        NcShaderInfo *slot = &shader_registry[i];
        if (!slot->used)
        {
            slot->used = true;
            slot->program = program;
            slot->vs_path = nc__dup(vs_path);
            slot->fs_path = nc__dup(fs_path);
            slot->vs_mtime = nc__file_mtime(vs_path);
            slot->fs_mtime = nc__file_mtime(fs_path);
            // Cache the 2D pipeline uniforms so the batch flush does not
            // have to look them up per draw.
            slot->loc_mvp = nc_gl.GetUniformLocation(program, "uMvp");
            slot->loc_texture = nc_gl.GetUniformLocation(program, "uTexture");
            NcShader handle = { (unsigned int)(i + 1) };
            return handle;
        }
    }
    nc_log(NC_LOG_ERROR, "nc_load_shader: shader registry full (%d)", NC_SHADER_MAX);
    nc_gl.DeleteProgram(program);
    NcShader none = { 0 };
    return none;
}

// Compile a shader pair and register it. Returns 0 handle on failure.
static NcShader nc__shader_compile(const char *vs_src, const char *fs_src,
                                   const char *vs_path, const char *fs_path)
{
    unsigned int program = nc__gl_compile_shaders(vs_src, fs_src, "user shader");
    if (program == 0)
    {
        NcShader none = { 0 };
        return none;
    }
    return nc__shader_register(program, vs_path, fs_path);
}

// Read a shader source file into a NUL-terminated buffer (the compiler
// wants strings; nc__read_file does not terminate).
static char *nc__read_source(const char *path)
{
    int size = 0;
    unsigned char *raw = nc__read_file(path, &size);
    if (raw == NULL)
        return NULL;
    char *src = (char *)malloc((size_t)size + 1);
    if (src == NULL)
    {
        free(raw);
        return NULL;
    }
    memcpy(src, raw, (size_t)size);
    src[size] = '\0';
    free(raw);
    return src;
}

//----------------------------------------------------------------------------------
// Shader API
//----------------------------------------------------------------------------------

NcShader nc_load_shader(const char *vs_path, const char *fs_path)
{
    NcShader none = { 0 };
    if (!nc.ready)
    {
        nc_log(NC_LOG_WARNING, "nc_load_shader: no window/GL context");
        return none;
    }
    if (vs_path == NULL || fs_path == NULL)
    {
        nc_log(NC_LOG_WARNING, "nc_load_shader: NULL path");
        return none;
    }

    char *vs_src = nc__read_source(vs_path);
    char *fs_src = nc__read_source(fs_path);
    if (vs_src == NULL || fs_src == NULL)
    {
        nc_log(NC_LOG_ERROR, "nc_load_shader: cannot read %s / %s", vs_path, fs_path);
        free(vs_src);
        free(fs_src);
        return none;
    }

    NcShader shader = nc__shader_compile(vs_src, fs_src, vs_path, fs_path);
    free(vs_src);
    free(fs_src);
    return shader;
}

NcShader nc_load_shader_from_string(const char *vs_src, const char *fs_src)
{
    NcShader none = { 0 };
    if (!nc.ready)
    {
        nc_log(NC_LOG_WARNING, "nc_load_shader_from_string: no window/GL context");
        return none;
    }
    if (vs_src == NULL || fs_src == NULL)
    {
        nc_log(NC_LOG_WARNING, "nc_load_shader_from_string: NULL source");
        return none;
    }
    return nc__shader_compile(vs_src, fs_src, NULL, NULL);
}

void nc_unload_shader(NcShader shader)
{
    NcShaderInfo *slot = nc__shader_slot(shader);
    if (slot == NULL)
        return;
    if (shader_mode_active)
        nc_end_shader_mode(); // flush pending draws, clear the override
    nc__flush_batch(); // never delete a program the pending batch still uses
    nc_gl.DeleteProgram(slot->program);
    free(slot->vs_path);
    free(slot->fs_path);
    memset(slot, 0, sizeof(*slot));
}

int nc_get_shader_location(NcShader shader, const char *uniform_name)
{
    NcShaderInfo *slot = nc__shader_slot(shader);
    if (slot == NULL || uniform_name == NULL)
        return -1;
    return nc_gl.GetUniformLocation(slot->program, uniform_name);
}

void nc_set_shader_value(NcShader shader, int location, const float *values, int count)
{
    NcShaderInfo *slot = nc__shader_slot(shader);
    if (slot == NULL || location < 0 || values == NULL || count < 1 || count > 4)
        return;
    nc_gl.UseProgram(slot->program);
    switch (count)
    {
    case 1: nc_gl.Uniform1f(location, values[0]); break;
    case 2: nc_gl.Uniform2f(location, values[0], values[1]); break;
    case 3: nc_gl.Uniform3f(location, values[0], values[1], values[2]); break;
    default: nc_gl.Uniform4f(location, values[0], values[1], values[2], values[3]); break;
    }
}

void nc_set_shader_value_int(NcShader shader, int location, const int *values, int count)
{
    NcShaderInfo *slot = nc__shader_slot(shader);
    if (slot == NULL || location < 0 || values == NULL || count < 1 || count > 4)
        return;
    nc_gl.UseProgram(slot->program);
    switch (count)
    {
    case 1: nc_gl.Uniform1i(location, values[0]); break;
    case 2: nc_gl.Uniform2i(location, values[0], values[1]); break;
    case 3: nc_gl.Uniform3i(location, values[0], values[1], values[2]); break;
    default: nc_gl.Uniform4i(location, values[0], values[1], values[2], values[3]); break;
    }
}

void nc_set_shader_value_matrix(NcShader shader, int location, NcMat4 matrix)
{
    NcShaderInfo *slot = nc__shader_slot(shader);
    if (slot == NULL || location < 0)
        return;
    nc_gl.UseProgram(slot->program);
    nc_gl.UniformMatrix4fv(location, 1, GL_FALSE, matrix.m);
}

// Rebuild a shader from the files it was loaded from. On failure the old
// program keeps running, so a broken edit never breaks the game.
static bool nc__shader_reload(NcShaderInfo *slot)
{
    if (slot->vs_path == NULL || slot->fs_path == NULL)
    {
        nc_log(NC_LOG_WARNING, "nc_reload_shader: shader was loaded from strings");
        return false;
    }

    char *vs_src = nc__read_source(slot->vs_path);
    char *fs_src = nc__read_source(slot->fs_path);
    if (vs_src == NULL || fs_src == NULL)
    {
        nc_log(NC_LOG_ERROR, "nc_reload_shader: cannot re-read %s / %s", slot->vs_path, slot->fs_path);
        free(vs_src);
        free(fs_src);
        return false;
    }

    unsigned int program = nc__gl_compile_shaders(vs_src, fs_src, "user shader");
    free(vs_src);
    free(fs_src);
    if (program == 0)
        return false; // compile failed; the old program still runs

    nc__flush_batch(); // the pending batch may still reference the old program
    nc_gl.DeleteProgram(slot->program);
    slot->program = program;
    slot->vs_mtime = nc__file_mtime(slot->vs_path);
    slot->fs_mtime = nc__file_mtime(slot->fs_path);
    slot->loc_mvp = nc_gl.GetUniformLocation(program, "uMvp");
    slot->loc_texture = nc_gl.GetUniformLocation(program, "uTexture");
    return true;
}

bool nc_reload_shader(NcShader shader)
{
    NcShaderInfo *slot = nc__shader_slot(shader);
    if (slot == NULL)
    {
        nc_log(NC_LOG_WARNING, "nc_reload_shader: invalid shader handle");
        return false;
    }
    return nc__shader_reload(slot);
}

void nc_begin_shader_mode(NcShader shader)
{
    NcShaderInfo *slot = nc__shader_slot(shader);
    if (slot == NULL)
    {
        nc_log(NC_LOG_WARNING, "nc_begin_shader_mode: invalid shader handle (mode unchanged)");
        return;
    }

#ifdef NC_SHADER_HOT_RELOAD
    // Recompile when the sources changed on disk. Cheap enough for a
    // per-frame call: two stat() calls until a save actually happens.
    if (nc__file_mtime(slot->vs_path) != slot->vs_mtime ||
        nc__file_mtime(slot->fs_path) != slot->fs_mtime)
    {
        if (nc__shader_reload(slot))
            nc_log(NC_LOG_INFO, "shader hot-reloaded (%s)", slot->fs_path);
    }
#endif

    nc__flush_batch(); // draw what is queued so far with the old program
    nc__draw2d_set_shader_override(slot->program, slot->loc_mvp, slot->loc_texture);
    shader_mode_active = true;
}

void nc_end_shader_mode(void)
{
    if (!shader_mode_active)
        return;
    nc__flush_batch(); // draw everything queued with the custom shader
    nc__draw2d_set_shader_override(0, -1, -1);
    shader_mode_active = false;
}

//----------------------------------------------------------------------------------
// Render textures
//----------------------------------------------------------------------------------



bool nc__texture_mode_active(void)
{
    return rt.fbo != 0;
}

// Pixel size of the current render target: the offscreen target when one
// is bound, else the window framebuffer. Returns true when offscreen.
bool nc__target_size(int *width, int *height)
{
    if (rt.fbo != 0)
    {
        if (width != NULL)
            *width = rt.width;
        if (height != NULL)
            *height = rt.height;
        return true;
    }
    if (width != NULL)
        *width = nc.fb_width;
    if (height != NULL)
        *height = nc.fb_height;
    return false;
}

NcRenderTexture nc_load_render_texture(int width, int height)
{
    NcRenderTexture target;
    memset(&target, 0, sizeof(target));

    if (!nc.ready)
    {
        nc_log(NC_LOG_WARNING, "nc_load_render_texture: no window/GL context");
        return target;
    }
    if (width <= 0 || height <= 0)
    {
        nc_log(NC_LOG_WARNING, "nc_load_render_texture: invalid size %dx%d", width, height);
        return target;
    }

    int max_size = 0;
    nc_gl.GetIntegerv(GL_MAX_TEXTURE_SIZE, &max_size);
    if (max_size > 0 && (width > max_size || height > max_size))
    {
        nc_log(NC_LOG_ERROR, "nc_load_render_texture: %dx%d exceeds GL_MAX_TEXTURE_SIZE (%d)",
               width, height, max_size);
        return target;
    }

    // Color target.
    unsigned int color = 0;
    nc_gl.GenTextures(1, &color);
    nc_gl.BindTexture(GL_TEXTURE_2D, color);
    nc_gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, NULL);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // Depth target as a texture, so shaders can sample it later (shadow
    // maps, depth fog). GL_DEPTH_COMPONENT is universally supported on
    // desktop; WebGL2 additionally requires the *sized* variant.
    unsigned int depth = 0;
    nc_gl.GenTextures(1, &depth);
    nc_gl.BindTexture(GL_TEXTURE_2D, depth);
#ifdef __EMSCRIPTEN__
    nc_gl.TexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT24, width, height, 0,
                     GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
#else
    nc_gl.TexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT, width, height, 0,
                     GL_DEPTH_COMPONENT, GL_UNSIGNED_INT, NULL);
#endif
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    // Framebuffer with both attachments.
    unsigned int fbo = 0;
    nc_gl.GenFramebuffers(1, &fbo);
    nc_gl.BindFramebuffer(GL_FRAMEBUFFER, fbo);
    nc_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, color, 0);
    nc_gl.FramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, depth, 0);
    unsigned int status = nc_gl.CheckFramebufferStatus(GL_FRAMEBUFFER);
    nc_gl.BindFramebuffer(GL_FRAMEBUFFER, 0);

    if (status != GL_FRAMEBUFFER_COMPLETE)
    {
        nc_log(NC_LOG_ERROR, "nc_load_render_texture: framebuffer incomplete (0x%04x) at %dx%d",
               status, width, height);
        nc_gl.DeleteFramebuffers(1, &fbo);
        nc_gl.DeleteTextures(1, &color);
        nc_gl.DeleteTextures(1, &depth);
        return target;
    }

    target.id = fbo;
    target.texture.id = color;
    target.texture.width = width;
    target.texture.height = height;
    target.texture.mipmaps = 1;
    target.texture.format = NC_PIXELFORMAT_RGBA8;
    target.depth.id = depth;
    target.depth.width = width;
    target.depth.height = height;
    target.depth.mipmaps = 1;
    target.depth.format = NC_PIXELFORMAT_RGBA8;
    target.width = width;
    target.height = height;
    return target;
}

void nc_unload_render_texture(NcRenderTexture target)
{
    // Without a GL context the objects are already gone with the window;
    // calling into GL with no context can crash some drivers.
    if (target.id == 0 || !nc.ready)
        return;
    if (rt.fbo == target.id)
        nc_end_texture_mode();
    nc_gl.DeleteFramebuffers(1, &target.id);
    nc_gl.DeleteTextures(1, &target.texture.id);
    nc_gl.DeleteTextures(1, &target.depth.id);
}

void nc_begin_texture_mode(NcRenderTexture target)
{
    if (!nc.ready || target.id == 0)
        return;
    if (rt.fbo != 0)
    {
        nc_log(NC_LOG_WARNING, "nc_begin_texture_mode: already inside texture mode (nesting not allowed)");
        return;
    }

    nc__flush_batch(); // the pending batch belongs to the window
    nc_gl.BindFramebuffer(GL_FRAMEBUFFER, target.id);
    rt.fbo = target.id;
    rt.width = target.width;
    rt.height = target.height;

    // Everything inside uses target pixels: viewport and projection. The
    // flipped offscreen projection keeps the target texture oriented like
    // every other Nocturne texture when it is drawn later.
    nc_gl.Viewport(0, 0, target.width, target.height);
    nc__draw2d_set_default_size(target.width, target.height, true);
}

void nc_end_texture_mode(void)
{
    if (rt.fbo == 0)
        return;

    nc__flush_batch(); // draw what is queued into the target first
    nc_gl.BindFramebuffer(GL_FRAMEBUFFER, 0);
    rt.fbo = 0;
    rt.width = 0;
    rt.height = 0;

    nc_gl.Viewport(0, 0, nc.fb_width, nc.fb_height);
    nc__draw2d_set_default_size(nc.window_width, nc.window_height, false);
}

//----------------------------------------------------------------------------------
// Render stats
//----------------------------------------------------------------------------------

NcRenderStats nc_get_render_stats(void)
{
    NcRenderStats out;
    out.draw_calls = nc__stats.draw_calls;
    out.triangles = nc__stats.triangles;
    out.vertices = nc__stats.vertices;
    out.state_changes = nc__stats.state_changes;
    return out;
}
