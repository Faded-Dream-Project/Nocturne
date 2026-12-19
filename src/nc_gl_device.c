/*
    nc_gl_device.c - graphics context selection and lifetime. Keep platform
    hints and profile-specific state out of the main loop.
*/

#include "nc_internal.h"
#include "nc_gl.h"
#include "nc_gfx.h"

#ifdef NC_GL33
static GLuint vertex_array;
#endif

void nc__glop_window_hints(void)
{
#if defined(NC_GLES3) && !defined(__EMSCRIPTEN__) && !defined(NC_NATIVE)
    glfwWindowHint(GLFW_CONTEXT_CREATION_API, GLFW_EGL_CONTEXT_API);
    glfwWindowHint(GLFW_CLIENT_API, GLFW_OPENGL_ES_API);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 0);
#elif defined(NC_GL33)
    glfwWindowHint(GLFW_CONTEXT_VERSION_MAJOR, 3);
    glfwWindowHint(GLFW_CONTEXT_VERSION_MINOR, 3);
    glfwWindowHint(GLFW_OPENGL_PROFILE, GLFW_OPENGL_CORE_PROFILE);
    glfwWindowHint(GLFW_OPENGL_FORWARD_COMPAT, GLFW_TRUE);
#endif
}

bool nc__glop_init(void)
{
    nc__res_init();
    if (!nc__gl_load())
        return false;
#ifdef NC_GL33
    // Core GL requires a VAO even when every draw specifies its own layout.
    nc_gl.GenVertexArrays(1, &vertex_array);
    if (!vertex_array)
        return false;
    nc_gl.BindVertexArray(vertex_array);
#endif
    if (!nc__draw2d_init() || !nc__draw3d_init())
        return false;
    nc__shader_init();
    return true;
}

void nc__glop_shutdown(void)
{
    nc__flush_batch();
    nc__shader_shutdown();
    nc__draw3d_shutdown();
    nc__draw2d_shutdown();
    // Retire the resource table last: the module shutdowns above still
    // unload meshes/textures through the public functions, which validate
    // against the table.
    nc__res_shutdown();
    nc__stats_reset();
#ifdef NC_GL33
    if (vertex_array)
        nc_gl.DeleteVertexArrays(1, &vertex_array);
    vertex_array = 0;
#endif
}

// Window masks use the default framebuffer's stencil attachment. Keep
// every draw ordered relative to mask changes, including batched 2D.
static bool nc__has_stencil(void)
{
    if (!nc.ready || nc__texture_mode_active())
        return false;
    GLint bits = 0;
#ifdef NC_GL33
    nc_gl.GetFramebufferAttachmentParameteriv(GL_FRAMEBUFFER, GL_STENCIL,
                                              GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE, &bits);
#else
    nc_gl.GetIntegerv(GL_STENCIL_BITS, &bits);
#endif
    return bits >= 8;
}

bool nc__glop_clear_stencil(void)
{
    if (!nc__has_stencil())
        return false;
    nc__flush_batch();
    nc_gl.StencilMask(0xff);
    nc_gl.Clear(GL_STENCIL_BUFFER_BIT);
    return true;
}

bool nc__glop_set_stencil_mode(NcStencilMode mode, unsigned char reference)
{
    if ((unsigned)mode > NC_STENCIL_NOT_EQUAL || !nc__has_stencil())
        return false;
    nc__flush_batch();
    if (mode == NC_STENCIL_OFF)
    {
        nc_gl.Disable(GL_STENCIL_TEST);
        return true;
    }
    nc_gl.Enable(GL_STENCIL_TEST);
    bool write = mode == NC_STENCIL_WRITE;
    GLenum test = mode == NC_STENCIL_EQUAL ? GL_EQUAL : GL_NOTEQUAL;
    nc_gl.StencilFunc(write ? GL_ALWAYS : test, reference, 0xff);
    nc_gl.StencilOp(GL_KEEP, GL_KEEP, write ? GL_REPLACE : GL_KEEP);
    return true;
}

unsigned int nc__glop_buffer(const void *data, size_t bytes, bool indices)
{
    if (!nc.window || !data || !bytes || bytes > PTRDIFF_MAX)
        return 0;
    GLuint id = 0;
    GLenum target = indices ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER;
    nc_gl.GenBuffers(1, &id);
    if (id)
    {
        nc_gl.BindBuffer(target, id);
        nc_gl.BufferData(target, (GLsizeiptr)bytes, data, GL_STATIC_DRAW);
    }
    return id;
}

unsigned int nc__glop_buffer_storage(const void *data, size_t bytes, size_t capacity, bool indices)
{
    if (!nc.window || bytes > capacity || capacity > PTRDIFF_MAX ||
        (!data && bytes) || (data && !bytes))
        return 0;
    GLuint id = 0;
    GLenum target = indices ? GL_ELEMENT_ARRAY_BUFFER : GL_ARRAY_BUFFER;
    nc_gl.GenBuffers(1, &id);
    if (!id)
        return 0;
    nc_gl.BindBuffer(target, id);
    // Full-capacity allocation (the tail beyond `bytes` is garbage but
    // never read: draws only touch index_count/vertex_count elements).
    nc_gl.BufferData(target, (GLsizeiptr)capacity, data, GL_DYNAMIC_DRAW);
    return id;
}

bool nc__glop_update_buffer(unsigned int buffer, const void *data, size_t bytes)
{
    if (!nc.ready || !data || !bytes || bytes > PTRDIFF_MAX || !nc_gl.IsBuffer(buffer))
        return false;
    nc__flush_mesh_batch();
    nc_gl.BindBuffer(GL_ARRAY_BUFFER, buffer);
    nc_gl.BufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)bytes, data);
    return true;
}

void nc__glop_free_buffer(unsigned int buffer)
{
    if (nc.window && buffer)
        nc_gl.DeleteBuffers(1, &buffer);
}

void nc__glop_sampler(NcTexture texture, int wrap_s, int wrap_t, int min_filter, int mag_filter)
{
    nc__flush_batch();
    nc_gl.BindTexture(GL_TEXTURE_2D, texture.id);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, wrap_s);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, wrap_t);
    if (mag_filter == GL_NEAREST || mag_filter == GL_LINEAR)
        nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag_filter);
    if (min_filter == GL_LINEAR || min_filter == GL_NEAREST ||
        (min_filter >= 0x2700 && min_filter <= 0x2703 && nc_generate_texture_mipmaps(&texture)))
        nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min_filter);
}

const NcGfxDriver nc__opengl = {
#define NC_QUERY(type, field, name, params, args) .field = nc__glop_##field,
#define NC_CMD(field, name, params, args) NC_QUERY(void, field, name, params, args)
#include "nc_gfx_api.h"
#undef NC_CMD
#undef NC_QUERY
};
