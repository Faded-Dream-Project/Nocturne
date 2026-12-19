/*
    nc_gfx.c - graphics context selection and lifetime. Keep platform
    hints and profile-specific state out of the main loop.
*/

#include "nc_internal.h"

#ifdef NC_GL33
static GLuint vertex_array;
#endif

void nc__gfx_window_hints(void)
{
#if defined(NC_GLES3) && !defined(__EMSCRIPTEN__)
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

bool nc__gfx_init(void)
{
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

void nc__gfx_shutdown(void)
{
    nc__flush_batch();
    nc__shader_shutdown();
    nc__draw3d_shutdown();
    nc__draw2d_shutdown();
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

bool nc_clear_stencil(void)
{
    if (!nc__has_stencil())
        return false;
    nc__flush_batch();
    nc_gl.StencilMask(0xff);
    nc_gl.Clear(GL_STENCIL_BUFFER_BIT);
    return true;
}

bool nc_set_stencil_mode(NcStencilMode mode, unsigned char reference)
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
