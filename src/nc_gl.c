/*
    nc_gl.c - OpenGL loader and helpers shared by the draw modules

    See nc_gl.h for the declaration story. The same loader works on
    Windows/macOS later: glfwGetProcAddress covers every platform.
*/

#include "nc_internal.h"
#include "nc_gl.h"

#include <stdio.h>
#include <stdlib.h>

// The function table itself; filled by nc__gl_load().
NcGl nc_gl = {0};

//----------------------------------------------------------------------------------
// Loading
//----------------------------------------------------------------------------------

// The GL function name must be passed as a separate string: some drivers
// (Mesa) return a non-NULL error stub for ANY unknown name, so a wrong
// name would silently load a function that returns garbage.
#define NC_GL_LOAD(field, type, glname)                                          \
    do                                                                           \
    {                                                                            \
        nc_gl.field = (nc_PFNGL##type##PROC)(size_t)glfwGetProcAddress(glname);  \
        if (nc_gl.field == NULL)                                                 \
            missing++;                                                           \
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
    NC_GL_LOAD(GetProgramiv, GETPROGRAMIV, "glGetProgramiv");
    NC_GL_LOAD(GetProgramInfoLog, GETPROGRAMINFOLOG, "glGetProgramInfoLog");
    NC_GL_LOAD(UseProgram, USEPROGRAM, "glUseProgram");
    NC_GL_LOAD(GetUniformLocation, GETUNIFORMLOCATION, "glGetUniformLocation");
    NC_GL_LOAD(Uniform1i, UNIFORM1I, "glUniform1i");
    NC_GL_LOAD(Uniform1f, UNIFORM1F, "glUniform1f");
    NC_GL_LOAD(Uniform2f, UNIFORM2F, "glUniform2f");
    NC_GL_LOAD(Uniform3f, UNIFORM3F, "glUniform3f");
    NC_GL_LOAD(Uniform4f, UNIFORM4F, "glUniform4f");
    NC_GL_LOAD(Uniform1fv, UNIFORM1FV, "glUniform1fv");
    NC_GL_LOAD(Uniform3fv, UNIFORM3FV, "glUniform3fv");
    NC_GL_LOAD(Uniform4fv, UNIFORM4FV, "glUniform4fv");
    NC_GL_LOAD(UniformMatrix4fv, UNIFORMMATRIX4FV, "glUniformMatrix4fv");
    NC_GL_LOAD(ReadPixels, READPIXELS, "glReadPixels");
    NC_GL_LOAD(Finish, FINISH, "glFinish");

    if (missing > 0)
    {
        nc_log(NC_LOG_ERROR, "nc__gl_load: %d OpenGL function(s) missing", missing);
        return false;
    }

    nc_gl.PixelStorei(GL_UNPACK_ALIGNMENT, 1); // rows are tightly packed
    nc_gl.PixelStorei(GL_PACK_ALIGNMENT, 1);

    const char *version = (const char *)nc_gl.GetString(0x1F02 /* GL_VERSION */);
    if (version)
        nc_log(NC_LOG_INFO, "OpenGL %s", version);

    return true;
}

//----------------------------------------------------------------------------------
// Shared GL helpers
//----------------------------------------------------------------------------------

// Compile a vertex+fragment shader pair. Logs and returns 0 on failure.
unsigned int nc__gl_compile_shaders(const char *vertex_src, const char *fragment_src, const char *name)
{
    GLuint program = 0;
    GLuint vs = nc_gl.CreateShader(GL_VERTEX_SHADER);
    GLuint fs = nc_gl.CreateShader(GL_FRAGMENT_SHADER);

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
        nc_gl.DeleteShader(vs);
        nc_gl.DeleteShader(fs);
        return 0;
    }

    nc_gl.ShaderSource(fs, 1, &fragment_src, NULL);
    nc_gl.CompileShader(fs);
    nc_gl.GetShaderiv(fs, GL_COMPILE_STATUS, &ok);
    if (!ok)
    {
        nc_gl.GetShaderInfoLog(fs, sizeof(log) - 1, &len, log);
        log[len] = '\0';
        nc_log(NC_LOG_ERROR, "%s: fragment shader: %s", name, log);
        nc_gl.DeleteShader(vs);
        nc_gl.DeleteShader(fs);
        return 0;
    }

    program = nc_gl.CreateProgram();
    nc_gl.AttachShader(program, vs);
    nc_gl.AttachShader(program, fs);
    nc_gl.LinkProgram(program);
    nc_gl.GetProgramiv(program, GL_LINK_STATUS, &ok);
    if (!ok)
    {
        nc_gl.GetProgramInfoLog(program, sizeof(log) - 1, &len, log);
        log[len] = '\0';
        nc_log(NC_LOG_ERROR, "%s: link: %s", name, log);
        nc_gl.DeleteProgram(program);
        nc_gl.DeleteShader(vs);
        nc_gl.DeleteShader(fs);
        return 0;
    }

    // Detached after linking; the program keeps working without them.
    nc_gl.DeleteShader(vs);
    nc_gl.DeleteShader(fs);
    return program;
}

// Read a rectangle of the framebuffer into RGBA bytes, top row first
// (Nocturne's screen-space convention; GL reads bottom-up, so rows flip).
void nc__read_pixels_rgba(int x, int y, int width, int height, void *out)
{
    unsigned char *pixels = (unsigned char *)malloc((size_t)width * height * 4);
    if (pixels == NULL)
        return;

    nc_gl.ReadPixels(x, nc.fb_height - y - height, width, height, GL_RGBA, GL_UNSIGNED_BYTE, pixels);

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

void nc_clear(NcColor color)
{
    if (!nc.ready)
        return;
    nc__flush_batch();
    nc_gl.ClearColor(color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f);
    nc_gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}
