/*
    nc_gl.c - OpenGL loader and thin GL helpers

    Nocturne does not depend on system GL headers. It declares the subset of
    desktop OpenGL (2.1-era calls, present everywhere) that it uses, loads
    the functions through GLFW after the context is created, and stores them
    in the nc_gl struct below. The same code works on Windows/macOS later.

    Constant values come from the OpenGL specification.
*/

#include "nc_internal.h"

//----------------------------------------------------------------------------------
// GL types (subset)
//----------------------------------------------------------------------------------

typedef void GLvoid;
typedef unsigned char GLboolean;
typedef char GLchar;
typedef unsigned int GLenum;
typedef unsigned int GLbitfield;
typedef unsigned int GLuint;
typedef int GLint;
typedef int GLsizei;
typedef unsigned char GLubyte;
typedef float GLfloat;
typedef float GLclampf;
typedef ptrdiff_t GLsizeiptr;
typedef ptrdiff_t GLintptr;

//----------------------------------------------------------------------------------
// GL constants used by Nocturne
//----------------------------------------------------------------------------------

#define GL_FALSE 0
#define GL_TRUE 1

#define GL_DEPTH_TEST 0x0B71
#define GL_BLEND 0x0BE2
#define GL_SCISSOR_TEST 0x0C11
#define GL_CULL_FACE 0x0B44

#define GL_COLOR_BUFFER_BIT 0x00004000
#define GL_DEPTH_BUFFER_BIT 0x00000100

// Blend factors
#define GL_ZERO 0
#define GL_ONE 1
#define GL_SRC_COLOR 0x0300
#define GL_ONE_MINUS_SRC_COLOR 0x0301
#define GL_SRC_ALPHA 0x0302
#define GL_ONE_MINUS_SRC_ALPHA 0x0303
#define GL_DST_COLOR 0x0306
#define GL_ONE_MINUS_DST_COLOR 0x0307

// Blend equations
#define GL_FUNC_ADD 0x8006
#define GL_FUNC_SUBTRACT 0x800A
#define GL_FUNC_REVERSE_SUBTRACT 0x800B

// Buffers
#define GL_ARRAY_BUFFER 0x8892
#define GL_ELEMENT_ARRAY_BUFFER 0x8893
#define GL_STATIC_DRAW 0x88E4
#define GL_STREAM_DRAW 0x88E0
#define GL_DYNAMIC_DRAW 0x88E8

// Attributes
#define GL_FLOAT 0x1406
#define GL_UNSIGNED_BYTE 0x1401
#define GL_UNSIGNED_SHORT 0x1403
#define GL_UNSIGNED_INT 0x1405

// Pixels and textures
#define GL_RGBA 0x1908
#define GL_RGB 0x1907
#define GL_RGBA8 0x8058
#define GL_RGB8 0x8051
#define GL_BGRA 0x80E1
#define GL_UNPACK_ALIGNMENT 0x0CF5
#define GL_PACK_ALIGNMENT 0x0D05
#define GL_TEXTURE_2D 0x0DE1
#define GL_TEXTURE_MIN_FILTER 0x2800
#define GL_TEXTURE_MAG_FILTER 0x2801
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_REPEAT 0x2901
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_MAX_TEXTURE_SIZE 0x0D33

// Shaders
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84

//----------------------------------------------------------------------------------
// GL function pointers (subset Nocturne uses)
//----------------------------------------------------------------------------------

typedef const GLubyte *(*nc_PFNGLGETSTRINGPROC)(GLenum name);
typedef void (*nc_PFNGLCLEARCOLORPROC)(GLclampf r, GLclampf g, GLclampf b, GLclampf a);
typedef void (*nc_PFNGLCLEARPROC)(GLbitfield mask);
typedef GLenum (*nc_PFNGLGETERRORPROC)(void);
typedef void (*nc_PFNGLGETINTEGERVPROC)(GLenum pname, GLint *data);
typedef void (*nc_PFNGLVIEWPORTPROC)(GLint x, GLint y, GLsizei width, GLsizei height);
typedef void (*nc_PFNGLSCISSORPROC)(GLint x, GLint y, GLsizei width, GLsizei height);
typedef void (*nc_PFNGLENABLEPROC)(GLenum cap);
typedef void (*nc_PFNGLDISABLEPROC)(GLenum cap);
typedef GLboolean (*nc_PFNGLISENABLEDPROC)(GLenum cap);
typedef void (*nc_PFNGLBLENDFUNCPROC)(GLenum sfactor, GLenum dfactor);
typedef void (*nc_PFNGLBLENDEQUATIONPROC)(GLenum mode);
typedef void (*nc_PFNGLGENBUFFERSPROC)(GLsizei n, GLuint *buffers);
typedef void (*nc_PFNGLDELETEBUFFERSPROC)(GLsizei n, const GLuint *buffers);
typedef void (*nc_PFNGLBINDBUFFERPROC)(GLenum target, GLuint buffer);
typedef void (*nc_PFNGLBUFFERDATAPROC)(GLenum target, GLsizeiptr size, const void *data, GLenum usage);
typedef void (*nc_PFNGLBUFFERSUBDATAPROC)(GLenum target, GLintptr offset, GLsizeiptr size, const void *data);
typedef void (*nc_PFNGLENABLEVERTEXATTRIBARRAYPROC)(GLuint index);
typedef void (*nc_PFNGLDISABLEVERTEXATTRIBARRAYPROC)(GLuint index);
typedef void (*nc_PFNGLVERTEXATTRIBPOINTERPROC)(GLuint index, GLint size, GLenum type,
                                                GLboolean normalized, GLsizei stride, const void *pointer);
typedef void (*nc_PFNGLDRAWARRAYSPROC)(GLenum mode, GLint first, GLsizei count);
typedef void (*nc_PFNGLDRAWELEMENTSPROC)(GLenum mode, GLsizei count, GLenum type, const void *indices);
typedef void (*nc_PFNGLGENTEXTURESPROC)(GLsizei n, GLuint *textures);
typedef void (*nc_PFNGLDELETETEXTURESPROC)(GLsizei n, const GLuint *textures);
typedef void (*nc_PFNGLBINDTEXTUREPROC)(GLenum target, GLuint texture);
typedef void (*nc_PFNGLTEXIMAGE2DPROC)(GLenum target, GLint level, GLint internalformat,
                                       GLsizei width, GLsizei height, GLint border,
                                       GLenum format, GLenum type, const void *pixels);
typedef void (*nc_PFNGLTEXSUBIMAGE2DPROC)(GLenum target, GLint level, GLint xoffset, GLint yoffset,
                                          GLsizei width, GLsizei height, GLenum format,
                                          GLenum type, const void *pixels);
typedef void (*nc_PFNGLTEXPARAMETERIPROC)(GLenum target, GLenum pname, GLint param);
typedef void (*nc_PFNGLPIXELSTOREIPROC)(GLenum pname, GLint param);
typedef GLuint (*nc_PFNGLCREATESHADERPROC)(GLenum type);
typedef void (*nc_PFNGLDELETESHADERPROC)(GLuint shader);
typedef void (*nc_PFNGLSHADERSOURCEPROC)(GLuint shader, GLsizei count,
                                         const GLchar *const *string, const GLint *length);
typedef void (*nc_PFNGLCOMPILESHADERPROC)(GLuint shader);
typedef void (*nc_PFNGLGETSHADERIVPROC)(GLuint shader, GLenum pname, GLint *params);
typedef void (*nc_PFNGLGETSHADERINFOLOGPROC)(GLuint shader, GLsizei bufSize, GLsizei *length, GLchar *infoLog);
typedef GLuint (*nc_PFNGLCREATEPROGRAMPROC)(void);
typedef void (*nc_PFNGLDELETEPROGRAMPROC)(GLuint program);
typedef void (*nc_PFNGLATTACHSHADERPROC)(GLuint program, GLuint shader);
typedef void (*nc_PFNGLLINKPROGRAMPROC)(GLuint program);
typedef void (*nc_PFNGLGETPROGRAMIVPROC)(GLuint program, GLenum pname, GLint *params);
typedef void (*nc_PFNGLGETPROGRAMINFOLOGPROC)(GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog);
typedef void (*nc_PFNGLUSEPROGRAMPROC)(GLuint program);
typedef GLint (*nc_PFNGLGETUNIFORMLOCATIONPROC)(GLuint program, const GLchar *name);
typedef void (*nc_PFNGLUNIFORM1IPROC)(GLint location, GLint v0);
typedef void (*nc_PFNGLUNIFORM1FPROC)(GLint location, GLfloat v0);
typedef void (*nc_PFNGLUNIFORM2FPROC)(GLint location, GLfloat v0, GLfloat v1);
typedef void (*nc_PFNGLUNIFORM3FPROC)(GLint location, GLfloat v0, GLfloat v1, GLfloat v2);
typedef void (*nc_PFNGLUNIFORM4FPROC)(GLint location, GLfloat v0, GLfloat v1, GLfloat v2, GLfloat v3);
typedef void (*nc_PFNGLUNIFORM1FVPROC)(GLint location, GLsizei count, const GLfloat *value);
typedef void (*nc_PFNGLUNIFORM3FVPROC)(GLint location, GLsizei count, const GLfloat *value);
typedef void (*nc_PFNGLUNIFORM4FVPROC)(GLint location, GLsizei count, const GLfloat *value);
typedef void (*nc_PFNGLUNIFORMMATRIX4FVPROC)(GLint location, GLsizei count, GLboolean transpose,
                                             const GLfloat *value);
typedef void (*nc_PFNGLREADPIXELSPROC)(GLint x, GLint y, GLsizei width, GLsizei height,
                                       GLenum format, GLenum type, void *pixels);
typedef void (*nc_PFNGLFINISHPROC)(void);

// Draw modes
#define GL_POINTS 0x0000
#define GL_LINES 0x0001
#define GL_TRIANGLES 0x0004

typedef struct NcGl {
    nc_PFNGLGETSTRINGPROC GetString;
    nc_PFNGLCLEARCOLORPROC ClearColor;
    nc_PFNGLCLEARPROC Clear;
    nc_PFNGLGETERRORPROC GetError;
    nc_PFNGLGETINTEGERVPROC GetIntegerv;
    nc_PFNGLVIEWPORTPROC Viewport;
    nc_PFNGLSCISSORPROC Scissor;
    nc_PFNGLENABLEPROC Enable;
    nc_PFNGLDISABLEPROC Disable;
    nc_PFNGLISENABLEDPROC IsEnabled;
    nc_PFNGLBLENDFUNCPROC BlendFunc;
    nc_PFNGLBLENDEQUATIONPROC BlendEquation;
    nc_PFNGLGENBUFFERSPROC GenBuffers;
    nc_PFNGLDELETEBUFFERSPROC DeleteBuffers;
    nc_PFNGLBINDBUFFERPROC BindBuffer;
    nc_PFNGLBUFFERDATAPROC BufferData;
    nc_PFNGLBUFFERSUBDATAPROC BufferSubData;
    nc_PFNGLENABLEVERTEXATTRIBARRAYPROC EnableVertexAttribArray;
    nc_PFNGLDISABLEVERTEXATTRIBARRAYPROC DisableVertexAttribArray;
    nc_PFNGLVERTEXATTRIBPOINTERPROC VertexAttribPointer;
    nc_PFNGLDRAWARRAYSPROC DrawArrays;
    nc_PFNGLDRAWELEMENTSPROC DrawElements;
    nc_PFNGLGENTEXTURESPROC GenTextures;
    nc_PFNGLDELETETEXTURESPROC DeleteTextures;
    nc_PFNGLBINDTEXTUREPROC BindTexture;
    nc_PFNGLTEXIMAGE2DPROC TexImage2D;
    nc_PFNGLTEXSUBIMAGE2DPROC TexSubImage2D;
    nc_PFNGLTEXPARAMETERIPROC TexParameteri;
    nc_PFNGLPIXELSTOREIPROC PixelStorei;
    nc_PFNGLCREATESHADERPROC CreateShader;
    nc_PFNGLDELETESHADERPROC DeleteShader;
    nc_PFNGLSHADERSOURCEPROC ShaderSource;
    nc_PFNGLCOMPILESHADERPROC CompileShader;
    nc_PFNGLGETSHADERIVPROC GetShaderiv;
    nc_PFNGLGETSHADERINFOLOGPROC GetShaderInfoLog;
    nc_PFNGLCREATEPROGRAMPROC CreateProgram;
    nc_PFNGLDELETEPROGRAMPROC DeleteProgram;
    nc_PFNGLATTACHSHADERPROC AttachShader;
    nc_PFNGLLINKPROGRAMPROC LinkProgram;
    nc_PFNGLGETPROGRAMIVPROC GetProgramiv;
    nc_PFNGLGETPROGRAMINFOLOGPROC GetProgramInfoLog;
    nc_PFNGLUSEPROGRAMPROC UseProgram;
    nc_PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation;
    nc_PFNGLUNIFORM1IPROC Uniform1i;
    nc_PFNGLUNIFORM1FPROC Uniform1f;
    nc_PFNGLUNIFORM2FPROC Uniform2f;
    nc_PFNGLUNIFORM3FPROC Uniform3f;
    nc_PFNGLUNIFORM4FPROC Uniform4f;
    nc_PFNGLUNIFORM1FVPROC Uniform1fv;
    nc_PFNGLUNIFORM3FVPROC Uniform3fv;
    nc_PFNGLUNIFORM4FVPROC Uniform4fv;
    nc_PFNGLUNIFORMMATRIX4FVPROC UniformMatrix4fv;
    nc_PFNGLREADPIXELSPROC ReadPixels;
    nc_PFNGLFINISHPROC Finish;
} NcGl;

NcGl nc_gl = {0}; // all loaders below fill this struct

//----------------------------------------------------------------------------------
// Loading
//----------------------------------------------------------------------------------

// Helper macro. The GL function name must be passed as a separate string:
// some drivers (Mesa) return a non-NULL error stub for ANY unknown name, so
// a wrong name silently loads a function that returns garbage.
#define NC_GL_LOAD(field, type, glname)                                              \
    do                                                                              \
    {                                                                               \
        nc_gl.field = (nc_PFNGL##type##PROC)(size_t)glfwGetProcAddress(glname);     \
        if (nc_gl.field == NULL)                                                    \
            missing++;                                                              \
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
// Public helpers implemented on top of the loader
//----------------------------------------------------------------------------------

void nc_clear(NcColor color)
{
    if (!nc.ready)
        return;
    nc_gl.ClearColor(color.r / 255.0f, color.g / 255.0f, color.b / 255.0f, color.a / 255.0f);
    nc_gl.Clear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
}
