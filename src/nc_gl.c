/*
    nc_gl.c - OpenGL loader and helpers shared by the draw modules

    See nc_gl.h for the declaration story. The same loader works on
    GLFW resolves desktop symbols. Native hosts provide their own resolver.
*/

#include "nc_internal.h"
#include "nc_gl.h"
#include "nc_gfx.h"

#include <stdio.h>
#include <stdlib.h>

// The function table itself; filled by nc__gl_load().
NcGl nc_gl = {0};

//----------------------------------------------------------------------------------
// Loading
//----------------------------------------------------------------------------------

#ifdef NC_NATIVE
#define nc__proc nc__native_proc
#else
#define nc__proc glfwGetProcAddress
#endif

// The GL function name must be passed as a separate string: some drivers
// (Mesa) return a non-NULL error stub for ANY unknown name, so a wrong
// name would silently load a function that returns garbage.
#define NC_GL_LOAD(field, type, glname)                                          \
    do                                                                           \
    {                                                                            \
        nc_gl.field = (nc_PFNGL##type##PROC)(size_t)nc__proc(glname);  \
        if (nc_gl.field == NULL)                                                 \
            missing++;                                                           \
    } while (0)

// Same, with a fallback name (core GL first, extension second).
#define NC_GL_LOAD2(field, type, glname1, glname2)                                 \
    do                                                                            \
    {                                                                             \
        nc_gl.field = (nc_PFNGL##type##PROC)(size_t)nc__proc(glname1);   \
        if (nc_gl.field == NULL)                                                  \
            nc_gl.field = (nc_PFNGL##type##PROC)(size_t)nc__proc(glname2); \
        if (nc_gl.field == NULL)                                                 \
            missing++;                                                            \
    } while (0)

bool nc__gl_load(void)
{
    int missing = 0;

    NC_GL_LOAD(GetString, GETSTRING, "glGetString");
    NC_GL_LOAD(ClearColor, CLEARCOLOR, "glClearColor");
    NC_GL_LOAD(Clear, CLEAR, "glClear");
    NC_GL_LOAD(GetError, GETERROR, "glGetError");
    NC_GL_LOAD(GetIntegerv, GETINTEGERV, "glGetIntegerv");
    NC_GL_LOAD(Viewport, VIEWPORT, "glViewport");
    NC_GL_LOAD(Scissor, SCISSOR, "glScissor");
    NC_GL_LOAD(Enable, ENABLE, "glEnable");
    NC_GL_LOAD(Disable, DISABLE, "glDisable");
    NC_GL_LOAD(IsEnabled, ISENABLED, "glIsEnabled");
    NC_GL_LOAD(BlendFunc, BLENDFUNC, "glBlendFunc");
    NC_GL_LOAD(BlendEquation, BLENDEQUATION, "glBlendEquation");
#ifdef NC_GL33
    typedef void (*nc_PFNGLGETATTACHMENTPROC)(GLenum, GLenum, GLenum, GLint *);
    NC_GL_LOAD(GetFramebufferAttachmentParameteriv, GETATTACHMENT,
               "glGetFramebufferAttachmentParameteriv");
    typedef void (*nc_PFNGLBINDVERTEXARRAYPROC)(GLuint);
    NC_GL_LOAD(GenVertexArrays, GENBUFFERS, "glGenVertexArrays");
    NC_GL_LOAD(BindVertexArray, BINDVERTEXARRAY, "glBindVertexArray");
    NC_GL_LOAD(DeleteVertexArrays, DELETEBUFFERS, "glDeleteVertexArrays");
#endif
    NC_GL_LOAD(GenBuffers, GENBUFFERS, "glGenBuffers");
    NC_GL_LOAD(DeleteBuffers, DELETEBUFFERS, "glDeleteBuffers");
    NC_GL_LOAD(BindBuffer, BINDBUFFER, "glBindBuffer");
    NC_GL_LOAD(BufferData, BUFFERDATA, "glBufferData");
    NC_GL_LOAD(BufferSubData, BUFFERSUBDATA, "glBufferSubData");
    NC_GL_LOAD(EnableVertexAttribArray, ENABLEVERTEXATTRIBARRAY, "glEnableVertexAttribArray");
    NC_GL_LOAD(DisableVertexAttribArray, DISABLEVERTEXATTRIBARRAY, "glDisableVertexAttribArray");
    NC_GL_LOAD(VertexAttribPointer, VERTEXATTRIBPOINTER, "glVertexAttribPointer");
    NC_GL_LOAD(DrawArrays, DRAWARRAYS, "glDrawArrays");
    NC_GL_LOAD(DrawElements, DRAWELEMENTS, "glDrawElements");
    NC_GL_LOAD(IsBuffer, ISBUFFER, "glIsBuffer");
    NC_GL_LOAD(IsTexture, ISTEXTURE, "glIsTexture");
    NC_GL_LOAD2(GenerateMipmap, GENERATEMIPMAP, "glGenerateMipmap", "glGenerateMipmapEXT");
    NC_GL_LOAD(DepthMask, DEPTHMASK, "glDepthMask");
    NC_GL_LOAD(CullFace, CULLFACE, "glCullFace");
    NC_GL_LOAD(StencilFunc, STENCILFUNC, "glStencilFunc");
    NC_GL_LOAD(StencilOp, STENCILOP, "glStencilOp");
    NC_GL_LOAD(StencilMask, STENCILMASK, "glStencilMask");
    NC_GL_LOAD(ActiveTexture, ACTIVETEXTURE, "glActiveTexture");
    NC_GL_LOAD(CompressedTexImage2D, COMPRESSEDTEXIMAGE2D, "glCompressedTexImage2D");
    NC_GL_LOAD(GenTextures, GENTEXTURES, "glGenTextures");
    NC_GL_LOAD(DeleteTextures, DELETETEXTURES, "glDeleteTextures");
    NC_GL_LOAD(BindTexture, BINDTEXTURE, "glBindTexture");
    NC_GL_LOAD(TexImage2D, TEXIMAGE2D, "glTexImage2D");
    NC_GL_LOAD(TexSubImage2D, TEXSUBIMAGE2D, "glTexSubImage2D");
    NC_GL_LOAD(TexParameteri, TEXPARAMETERI, "glTexParameteri");
    NC_GL_LOAD(PixelStorei, PIXELSTOREI, "glPixelStorei");
    NC_GL_LOAD(CreateShader, CREATESHADER, "glCreateShader");
    NC_GL_LOAD(DeleteShader, DELETESHADER, "glDeleteShader");
    NC_GL_LOAD(ShaderSource, SHADERSOURCE, "glShaderSource");
    NC_GL_LOAD(CompileShader, COMPILESHADER, "glCompileShader");
    NC_GL_LOAD(GetShaderiv, GETSHADERIV, "glGetShaderiv");
    NC_GL_LOAD(GetShaderInfoLog, GETSHADERINFOLOG, "glGetShaderInfoLog");
    NC_GL_LOAD(CreateProgram, CREATEPROGRAM, "glCreateProgram");
    NC_GL_LOAD(DeleteProgram, DELETEPROGRAM, "glDeleteProgram");
    NC_GL_LOAD(AttachShader, ATTACHSHADER, "glAttachShader");
    NC_GL_LOAD(LinkProgram, LINKPROGRAM, "glLinkProgram");
    NC_GL_LOAD(BindAttribLocation, BINDATTRIBLOCATION, "glBindAttribLocation");
    NC_GL_LOAD(GetProgramiv, GETPROGRAMIV, "glGetProgramiv");
    NC_GL_LOAD(GetProgramInfoLog, GETPROGRAMINFOLOG, "glGetProgramInfoLog");
    NC_GL_LOAD(UseProgram, USEPROGRAM, "glUseProgram");
    NC_GL_LOAD(GetUniformLocation, GETUNIFORMLOCATION, "glGetUniformLocation");
    NC_GL_LOAD(Uniform1i, UNIFORM1I, "glUniform1i");
    NC_GL_LOAD(Uniform2i, UNIFORM2I, "glUniform2i");
    NC_GL_LOAD(Uniform3i, UNIFORM3I, "glUniform3i");
    NC_GL_LOAD(Uniform4i, UNIFORM4I, "glUniform4i");
    NC_GL_LOAD(Uniform1f, UNIFORM1F, "glUniform1f");
    NC_GL_LOAD(Uniform2f, UNIFORM2F, "glUniform2f");
    NC_GL_LOAD(Uniform3f, UNIFORM3F, "glUniform3f");
    NC_GL_LOAD(Uniform4f, UNIFORM4F, "glUniform4f");
    NC_GL_LOAD(Uniform1fv, UNIFORM1FV, "glUniform1fv");
    NC_GL_LOAD(Uniform3fv, UNIFORM3FV, "glUniform3fv");
    NC_GL_LOAD(Uniform4fv, UNIFORM4FV, "glUniform4fv");
    NC_GL_LOAD(UniformMatrix4fv, UNIFORMMATRIX4FV, "glUniformMatrix4fv");
    NC_GL_LOAD(ReadPixels, READPIXELS, "glReadPixels");
    NC_GL_LOAD(GetTexImage, GETTEXIMAGE, "glGetTexImage");
    NC_GL_LOAD(DrawBuffer, DRAWBUFFER, "glDrawBuffer");
    NC_GL_LOAD(GetBooleanv, GETBOOLEANV, "glGetBooleanv");
    NC_GL_LOAD(ReadBuffer, READBUFFER, "glReadBuffer");
    NC_GL_LOAD(Finish, FINISH, "glFinish");
    // Framebuffer objects: core since GL 3.0, exported as *EXT before that.
    // Try the core name first, then the EXT one; either resolves on every
    // driver we know of (Mesa, NVIDIA, AMD, Intel).
    NC_GL_LOAD2(GenFramebuffers, GENFRAMEBUFFERS, "glGenFramebuffers", "glGenFramebuffersEXT");
    NC_GL_LOAD2(DeleteFramebuffers, DELETEFRAMEBUFFERS, "glDeleteFramebuffers", "glDeleteFramebuffersEXT");
    NC_GL_LOAD2(BindFramebuffer, BINDFRAMEBUFFER, "glBindFramebuffer", "glBindFramebufferEXT");
    NC_GL_LOAD2(FramebufferTexture2D, FRAMEBUFFERTEXTURE2D, "glFramebufferTexture2D", "glFramebufferTexture2DEXT");
    NC_GL_LOAD2(CheckFramebufferStatus, CHECKFRAMEBUFFERSTATUS, "glCheckFramebufferStatus", "glCheckFramebufferStatusEXT");

    if (missing > 0)
    {
        nc_log(NC_LOG_ERROR, "nc__gl_load: %d OpenGL function(s) missing", missing);
        return false;
    }

    // Optional on older desktop drivers. The single-sample path still works.
    NC_GL_LOAD2(GenRenderbuffers, GENRENDERBUFFERS,
                "glGenRenderbuffers", "glGenRenderbuffersEXT");
    NC_GL_LOAD2(DeleteRenderbuffers, DELETERENDERBUFFERS,
                "glDeleteRenderbuffers", "glDeleteRenderbuffersEXT");
    NC_GL_LOAD2(BindRenderbuffer, BINDRENDERBUFFER,
                "glBindRenderbuffer", "glBindRenderbufferEXT");
    NC_GL_LOAD2(RenderbufferStorageMultisample, RENDERBUFFERSTORAGEMULTISAMPLE,
                "glRenderbufferStorageMultisample", "glRenderbufferStorageMultisampleEXT");
    NC_GL_LOAD2(FramebufferRenderbuffer, FRAMEBUFFERRENDERBUFFER,
                "glFramebufferRenderbuffer", "glFramebufferRenderbufferEXT");
    NC_GL_LOAD2(BlitFramebuffer, BLITFRAMEBUFFER,
                "glBlitFramebuffer", "glBlitFramebufferEXT");
    if (missing)
        nc_gl.BlitFramebuffer = NULL;

    missing = 0;
    NC_GL_LOAD2(VertexAttribDivisor, VERTEXATTRIBDIVISOR,
                "glVertexAttribDivisor", "glVertexAttribDivisorARB");
    NC_GL_LOAD2(DrawElementsInstanced, DRAWELEMENTSINSTANCED,
                "glDrawElementsInstanced", "glDrawElementsInstancedARB");
    if (missing)
        nc_gl.DrawElementsInstanced = NULL;

    nc_gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1); // rows are tightly packed
    nc_gl.PixelStorei(GL_PACK_ALIGNMENT, 1);

    const char *version = (const char *)nc_gl.GetString(0x1F02 /* GL_VERSION */);
    if (version)
    {
        const char *renderer = (const char *)nc_gl.GetString(0x1F01 /* GL_RENDERER */);
        nc_log(NC_LOG_INFO, "OpenGL %s (%s)", version, renderer ? renderer : "?");
    }

    return true;
}

//----------------------------------------------------------------------------------
// Shared GL helpers
//----------------------------------------------------------------------------------

#if defined(NC_GLES3) || defined(NC_GL33)
//----------------------------------------------------------------------------------
// Legacy GLSL to GLSL ES 300 or GLSL 330 core
//----------------------------------------------------------------------------------

// Modern contexts need explicit inputs and outputs, while Nocturne's shaders - and the
// shaders games hand to nc_load_shader() - are written in the desktop
// dialect (implicit 120, or an explicit "#version 330 core"). The
// differences in that dialect are a small fixed set, so the same source
// strings are translated here instead of maintaining two shader copies:
//   * any #version line  -> "#version 300 es" + precision statements
//   * gl_FragColor      -> a declared out variable (gone in ES 300)
//   * attribute/varying -> in/out
//   * texture2D()       -> texture()
// Everything else (uniforms, mat4, layout locations) already matches.
static bool nc__glsl_isident(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
           (c >= '0' && c <= '9') || c == '_';
}

// Returns a malloc'd modern translation of `src`, or NULL on allocation
// failure (the caller then falls back to the original and lets the
// shader compiler produce the error).
static char *nc__glsl_modern(const char *src, bool fragment)
{
    if (src == NULL)
        return NULL;

    // Drop a leading #version directive (and any blank lines before it).
    const char *body = src;
    while (*body == '\n' || *body == '\r' || *body == ' ' || *body == '\t')
        body++;
    if (strncmp(body, "#version", 8) == 0)
    {
        while (*body != '\0' && *body != '\n')
            body++;
        if (*body == '\n')
            body++;
    }

    // Does the fragment shader use gl_FragColor? If not, it already
    // declares its own output (330-style) and must not get ours on top:
    // two outs at location 0 would fail to link.
    bool frag_color = false;
    if (fragment)
    {
        for (const char *p = body; *p != '\0'; p++)
            if (strncmp(p, "gl_FragColor", 12) == 0 && (p == body || !nc__glsl_isident(p[-1])) &&
                !nc__glsl_isident(p[12]))
            {
                frag_color = true;
                break;
            }
    }

    // Every rewrite is shorter than the word it replaces, so the prefix
    // plus the body always fits in this much.
    char *out = (char *)malloc(strlen(body) + 160);
    if (out == NULL)
        return NULL;
    char *dst = out;

#ifdef NC_GL33
    dst += sprintf(dst, "#version 330 core\n");
#else
    dst += sprintf(dst, "#version 300 es\n");
    dst += sprintf(dst, "precision highp float;\nprecision highp int;\n");
#endif
    if (frag_color)
        dst += sprintf(dst, "out vec4 nc_frag_out;\n");

    // Word-wise copy with the renames; non-identifier bytes pass through.
    const char *s = body;
    while (*s != '\0')
    {
        if (!nc__glsl_isident(*s))
        {
            *dst++ = *s++;
            continue;
        }
        const char *start = s;
        while (nc__glsl_isident(*s))
            s++;
        size_t len = (size_t)(s - start);

        if (!fragment && len == 9 && memcmp(start, "attribute", 9) == 0)
        {
            memcpy(dst, "in", 2);
            dst += 2;
        }
        else if (len == 7 && memcmp(start, "varying", 7) == 0)
        {
            if (fragment)
            {
                memcpy(dst, "in", 2);
                dst += 2;
            }
            else
            {
                memcpy(dst, "out", 3);
                dst += 3;
            }
        }
        else if (frag_color && len == 12 && memcmp(start, "gl_FragColor", 12) == 0)
        {
            memcpy(dst, "nc_frag_out", 11);
            dst += 11;
        }
        else if ((len == 9 && memcmp(start, "texture2D", 9) == 0) ||
                 (len == 11 && memcmp(start, "textureCube", 11) == 0))
        {
            memcpy(dst, "texture", 7);
            dst += 7;
        }
        else
        {
            memcpy(dst, start, len);
            dst += len;
        }
    }
    *dst = '\0';
    return out;
}
#endif

// Compile a vertex+fragment shader pair. Logs and returns 0 on failure.
unsigned int nc__gl_compile_shaders(const char *vertex_src, const char *fragment_src, const char *name)
{
    GLuint program = 0;
    GLuint vs = nc_gl.CreateShader(GL_VERTEX_SHADER);
    GLuint fs = nc_gl.CreateShader(GL_FRAGMENT_SHADER);

#if defined(NC_GLES3) || defined(NC_GL33)
    // Translate to the selected shader dialect; on
    // failure fall back to the original so the compiler still speaks.
    char *es_vs = nc__glsl_modern(vertex_src, false);
    char *es_fs = nc__glsl_modern(fragment_src, true);
    if (es_vs != NULL && es_fs != NULL)
    {
        vertex_src = es_vs;
        fragment_src = es_fs;
    }
#endif

    GLint ok = 0;
    GLsizei len = 0;
    char log[1024];

    nc_gl.ShaderSource(vs, 1, &vertex_src, NULL);
    nc_gl.CompileShader(vs);
    nc_gl.GetShaderiv(vs, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        nc_gl.GetShaderInfoLog(vs, sizeof(log) - 1, &len, log);
        log[len] = '\0';
        nc_log(NC_LOG_ERROR, "%s: vertex shader: %s", name, log);
        goto fail;
    }

    nc_gl.ShaderSource(fs, 1, &fragment_src, NULL);
    nc_gl.CompileShader(fs);
    nc_gl.GetShaderiv(fs, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        nc_gl.GetShaderInfoLog(fs, sizeof(log) - 1, &len, log);
        log[len] = '\0';
        nc_log(NC_LOG_ERROR, "%s: fragment shader: %s", name, log);
        goto fail;
    }

    program = nc_gl.CreateProgram();
    nc_gl.AttachShader(program, vs);
    nc_gl.AttachShader(program, fs);
    // The vertex layout is a fixed contract, matching the NcVertex3D
    // struct order: aPos/aNormal/aUV/aColor at attribute slots 0..3
    // (see nc_draw2d.c / nc_draw3d.c). Bind the names to those slots
    // before linking: GLSL linkers are free to assign their own order
    // otherwise - Apple's does - which silently feeds vertices into
    // the wrong attributes and draws nothing.
    // (Binding names a shader does not use is allowed and ignored.)
    nc_gl.BindAttribLocation(program, 0, "aPos");
    nc_gl.BindAttribLocation(program, 1, "aNormal");
    nc_gl.BindAttribLocation(program, 2, "aUV");
    nc_gl.BindAttribLocation(program, 3, "aColor");
    nc_gl.BindAttribLocation(program, 4, "aInstance");
    nc_gl.BindAttribLocation(program, 8, "aJoints");
    nc_gl.BindAttribLocation(program, 9, "aWeights");
    nc_gl.LinkProgram(program);
    nc_gl.GetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok)
    {
        nc_gl.GetProgramInfoLog(program, sizeof(log) - 1, &len, log);
        log[len] = '\0';
        nc_log(NC_LOG_ERROR, "%s: link: %s", name, log);
        nc_gl.DeleteProgram(program);
        program = 0;
        goto fail;
    }

    // Detached after linking; the program keeps working without them.
    nc_gl.DeleteShader(vs);
    nc_gl.DeleteShader(fs);
#if defined(NC_GLES3) || defined(NC_GL33)
    free(es_vs);
    free(es_fs);
#endif
    return program;

fail:
    nc_gl.DeleteShader(vs);
    nc_gl.DeleteShader(fs);
#if defined(NC_GLES3) || defined(NC_GL33)
    free(es_vs);
    free(es_fs);
#endif
    return 0;
}

// Read a rectangle of the framebuffer into RGBA bytes, top row first
// (Nocturne's screen-space convention; GL reads bottom-up, so rows flip).
// Works against whatever render target is currently bound: the window or
// an nc_begin_texture_mode() offscreen target.

// One-pixel probe: the same flip as the full read, for a 1x1 rect.
NcColor nc__glop_read_screen_pixel(int x, int y)
{
    NcColor out = {0, 0, 0, 0};
    unsigned char rgba[4] = {0, 0, 0, 0};
    int target_height = nc.fb_height;
    bool offscreen = nc__target_size(NULL, &target_height);
    if (offscreen)
    {
        nc__resolve_target();
        nc_gl.ReadPixels(x, y, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        nc__restore_target();
    }
    else
    {
        // Post-swap the pair's state is driver-specific (see the
        // full-screen read path): read the surviving buffer first and
        // fall back to the other when the read is entirely zero (the
        // never-drawn back buffer of the first frame; example 35's
        // first center-pixel read returned 0,0,0,0 on a real GPU).
        bool live_back = nc.drawing_open;
#ifdef _WIN32
        GLenum first = live_back ? GL_BACK : GL_FRONT;
#else
        GLenum first = GL_BACK;
#endif
        if (nc_gl.ReadBuffer && first != GL_BACK)
            nc_gl.ReadBuffer(first);
        nc_gl.ReadPixels(x, target_height - y - 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, rgba);
        if (nc_gl.ReadBuffer && first != GL_BACK)
            nc_gl.ReadBuffer(GL_BACK);
        if (!live_back && nc_gl.ReadBuffer &&
            rgba[0] == 0 && rgba[1] == 0 && rgba[2] == 0 && rgba[3] == 0)
        {
            GLenum other = first == GL_BACK ? GL_FRONT : GL_BACK;
            unsigned char alt[4] = {0, 0, 0, 0};
            nc_gl.ReadBuffer(other);
            nc_gl.ReadPixels(x, target_height - y - 1, 1, 1, GL_RGBA, GL_UNSIGNED_BYTE, alt);
            nc_gl.ReadBuffer(GL_BACK);
            if (alt[0] | alt[1] | alt[2] | alt[3])
                memcpy(rgba, alt, 4);
        }
    }
    out.r = rgba[0];
    out.g = rgba[1];
    out.b = rgba[2];
    out.a = rgba[3];
    return out;
}

// GL state snapshot for the shadow-pass diagnostics (example 35).
bool nc__glop_debug_gl_state(NcGLState *out)
{
    if (out == NULL)
        return false;
    GLint fbo = 0, draw = 0, vp[4] = {0};
    GLboolean mask = 0;
    nc_gl.GetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &fbo);
    nc_gl.GetIntegerv(GL_DRAW_BUFFER, &draw);
    nc_gl.GetIntegerv(GL_VIEWPORT, vp);
    nc_gl.GetBooleanv(GL_DEPTH_WRITEMASK, &mask);
    out->framebuffer = (unsigned int)fbo;
    out->draw_buffer = (unsigned int)draw;
    out->viewport_w = vp[2];
    out->viewport_h = vp[3];
    out->depth_mask = mask ? 1 : 0;
    out->gl_error = nc_gl.GetError();
    return true;
}

void nc__glop_read_pixels_rgba(int x, int y, int width, int height, void *out)
{
    unsigned char *pixels = (unsigned char *)malloc((size_t)width * height * 4);
    if (pixels == NULL)
        return;

    int target_height = nc.fb_height;
    bool offscreen = nc__target_size(NULL, &target_height);

    // Offscreen targets draw with a flipped projection, so their user
    // coordinates already line up with GL storage: no height offset. The
    // row flip below still applies (GL reads bottom-up, users want
    // top-first).
    // Screen reads run after glfwSwapBuffers, where the back buffer's
    // content is undefined (Windows Mesa flips the pair): read the FRONT
    // buffer, the one just presented, and restore the read buffer after.
    if (offscreen)
    {
        nc__resolve_target();
        nc_gl.ReadPixels(x, y, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        nc__restore_target();
    }
    else
    {
        // Which buffer holds the frame depends on WHEN this runs:
        // mid-frame (inside begin/end_drawing) the back buffer is live;
        // after glfwSwapBuffers the pair's state is driver-specific -
        // X11 Mesa swaps by copy (the back stays valid), the Windows
        // llvmpipe build flips (the presented image lands in the front
        // and the back keeps stale content). Read the platform's
        // surviving buffer first, then fall back to the other when that
        // read is entirely zero (a cleared buffer; a rendered frame has
        // non-zero alpha at minimum).
        bool live_back = nc.drawing_open;
        // Windows: post-swap the fresh frame is the just-presented front.
        // X11/Wayland: the swap is a copy; the back buffer stays valid.
#ifdef _WIN32
        GLenum first = live_back ? GL_BACK : GL_FRONT;
#else
        GLenum first = GL_BACK;
#endif
        if (nc_gl.ReadBuffer && first != GL_BACK)
            nc_gl.ReadBuffer(first);
        nc_gl.ReadPixels(x, target_height - y - height, width, height,
                         GL_RGBA, GL_UNSIGNED_BYTE, pixels);
        if (nc_gl.ReadBuffer && first != GL_BACK)
            nc_gl.ReadBuffer(GL_BACK);
        if (!live_back && nc_gl.ReadBuffer)
        {
            long sum = 0;
            for (size_t i = 0; i < (size_t)width * height * 4; i++)
                sum += pixels[i];
            if (sum == 0)
            {
                // The preferred buffer was cleared: the other one.
                GLenum other = first == GL_BACK ? GL_FRONT : GL_BACK;
                unsigned char *other_pixels = malloc((size_t)width * height * 4);
                if (other_pixels != NULL)
                {
                    nc_gl.ReadBuffer(other);
                    nc_gl.ReadPixels(x, target_height - y - height, width, height,
                                     GL_RGBA, GL_UNSIGNED_BYTE, other_pixels);
                    nc_gl.ReadBuffer(GL_BACK);
                    long other_sum = 0;
                    for (size_t i = 0; i < (size_t)width * height * 4; i++)
                        other_sum += other_pixels[i];
                    if (other_sum > 0)
                        memcpy(pixels, other_pixels, (size_t)width * height * 4);
                    free(other_pixels);
                }
            }
        }
    }

    unsigned char *dst = (unsigned char *)out;
    for (int row = 0; row < height; row++)
        memcpy(dst + (size_t)row * width * 4,
               pixels + (size_t)(height - 1 - row) * width * 4,
               (size_t)width * 4);
    free(pixels);
}

//----------------------------------------------------------------------------------
// Public helpers implemented on top of the loader
//----------------------------------------------------------------------------------

void nc__glop_clear(NcColor color)
{
    if (!nc.ready)
        return;
    nc__flush_batch();
    nc_gl.ClearColor(color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f);
    nc_gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}
