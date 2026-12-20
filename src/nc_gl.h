/*
    nc_gl.h - internal OpenGL declarations shared by Nocturne's modules

    Nocturne does not depend on system GL headers: this file declares the
    desktop-GL subset (2.1-era calls, present everywhere) that the library
    uses, and nc_gl.c loads the functions through GLFW after context creation.
    Constant values come from the OpenGL specification.
*/

#ifndef NC_GL_H
#define NC_GL_H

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

#define GL_STENCIL_TEST 0x0B90
#define GL_STENCIL 0x1802
#define GL_FRAMEBUFFER_ATTACHMENT_STENCIL_SIZE 0x8217
#define GL_DRAW_BUFFER 0x0BA0
#define GL_NO_ERROR 0
#define GL_READ_BUFFER 0x0C02
#define GL_VIEWPORT 0x0BA2
#define GL_DEPTH_WRITEMASK 0x0B74
#define GL_DRAW_FRAMEBUFFER_BINDING 0x8CA6
#define GL_NONE 0
#define GL_FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER 0x8CDB
#define GL_MAX_TEXTURE_UNITS 0x84E2 // active texture limit query (not used directly)
#define GL_STENCIL_BITS 0x0D57
#define GL_STENCIL_BUFFER_BIT 0x0400
#define GL_KEEP 0x1E00
#define GL_REPLACE 0x1E01
#define GL_ALWAYS 0x0207
#define GL_EQUAL 0x0202
#define GL_NOTEQUAL 0x0205
#define GL_FRONT 0x0404
#define GL_BACK 0x0405
#define GL_LINE_LOOP 0x0002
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
#define GL_DST_ALPHA 0x0304
#define GL_ONE_MINUS_DST_ALPHA 0x0305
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

// Draw modes
#define GL_POINTS 0x0000
#define GL_LINES 0x0001
#define GL_TRIANGLES 0x0004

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
#define GL_TEXTURE0 0x84C0
#define GL_TEXTURE2 0x84C2
#define GL_TEXTURE3 0x84C3
#define GL_TEXTURE4 0x84C4
#define GL_TEXTURE5 0x84C5
#define GL_TEXTURE1 0x84C1
#define GL_TEXTURE_CUBE_MAP 0x8513
#define GL_TEXTURE_CUBE_MAP_POSITIVE_X 0x8515
#define GL_TEXTURE_WRAP_R 0x8072
#define GL_MAX_CUBE_MAP_TEXTURE_SIZE 0x851C
#define GL_NUM_COMPRESSED_TEXTURE_FORMATS 0x86A2
#define GL_COMPRESSED_TEXTURE_FORMATS 0x86A3
#define GL_COMPRESSED_RGB_S3TC_DXT1_EXT 0x83F0
#define GL_COMPRESSED_RGBA_S3TC_DXT5_EXT 0x83F3
#define GL_COMPRESSED_RGB8_ETC2 0x9274
#define GL_COMPRESSED_RGBA8_ETC2_EAC 0x9278
#define GL_COMPRESSED_RGBA_ASTC_4x4_KHR 0x93B0
#define GL_TEXTURE_WRAP_S 0x2802
#define GL_TEXTURE_WRAP_T 0x2803
#define GL_NEAREST 0x2600
#define GL_LINEAR 0x2601
#define GL_LINEAR_MIPMAP_LINEAR 0x2703
#define GL_MIRRORED_REPEAT 0x8370
#define GL_TEXTURE_MAX_ANISOTROPY_EXT 0x84FE
#define GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT 0x84FF
#define GL_REPEAT 0x2901
#define GL_CLAMP_TO_EDGE 0x812F
#define GL_MAX_TEXTURE_SIZE 0x0D33

// Shaders
#define GL_VERTEX_SHADER 0x8B31
#define GL_FRAGMENT_SHADER 0x8B30
#define GL_COMPILE_STATUS 0x8B81
#define GL_LINK_STATUS 0x8B82
#define GL_INFO_LOG_LENGTH 0x8B84

// Framebuffer objects (render textures)
#define GL_FRAMEBUFFER 0x8D40
#define GL_RENDERBUFFER 0x8D41
#define GL_READ_FRAMEBUFFER 0x8CA8
#define GL_DRAW_FRAMEBUFFER 0x8CA9
#define GL_MAX_SAMPLES 0x8D57
#define GL_COLOR_ATTACHMENT0 0x8CE0
#define GL_DEPTH_ATTACHMENT 0x8D00
#define GL_FRAMEBUFFER_COMPLETE 0x8CD5
#define GL_DEPTH_COMPONENT 0x1902
#define GL_DEPTH_COMPONENT24 0x81A6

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
typedef GLboolean (*nc_PFNGLISBUFFERPROC)(GLuint buffer);
typedef GLboolean (*nc_PFNGLISTEXTUREPROC)(GLuint texture);
typedef void (*nc_PFNGLGENERATEMIPMAPPROC)(GLenum target);
typedef void (*nc_PFNGLDEPTHMASKPROC)(GLboolean enabled);
typedef void (*nc_PFNGLCULLFACEPROC)(GLenum face);
typedef void (*nc_PFNGLSTENCILFUNCPROC)(GLenum func, GLint ref, GLuint mask);
typedef void (*nc_PFNGLSTENCILOPPROC)(GLenum fail, GLenum depth_fail, GLenum pass);
typedef void (*nc_PFNGLSTENCILMASKPROC)(GLuint mask);
typedef void (*nc_PFNGLVERTEXATTRIBDIVISORPROC)(GLuint index, GLuint divisor);
typedef void (*nc_PFNGLDRAWELEMENTSINSTANCEDPROC)(GLenum mode, GLsizei count, GLenum type,
                                                 const void *indices, GLsizei instances);
typedef void (*nc_PFNGLACTIVETEXTUREPROC)(GLenum unit);
typedef void (*nc_PFNGLCOMPRESSEDTEXIMAGE2DPROC)(GLenum target, GLint level, GLenum format,
                                                GLsizei width, GLsizei height, GLint border,
                                                GLsizei bytes, const void *data);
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
typedef void (*nc_PFNGLBINDATTRIBLOCATIONPROC)(GLuint program, GLuint index, const GLchar *name);
typedef void (*nc_PFNGLGETPROGRAMIVPROC)(GLuint program, GLenum pname, GLint *params);
typedef void (*nc_PFNGLGETPROGRAMINFOLOGPROC)(GLuint program, GLsizei bufSize, GLsizei *length, GLchar *infoLog);
typedef void (*nc_PFNGLUSEPROGRAMPROC)(GLuint program);
typedef GLint (*nc_PFNGLGETUNIFORMLOCATIONPROC)(GLuint program, const GLchar *name);
typedef void (*nc_PFNGLUNIFORM1IPROC)(GLint location, GLint v0);
typedef void (*nc_PFNGLUNIFORM2IPROC)(GLint location, GLint v0, GLint v1);
typedef void (*nc_PFNGLUNIFORM3IPROC)(GLint location, GLint v0, GLint v1, GLint v2);
typedef void (*nc_PFNGLUNIFORM4IPROC)(GLint location, GLint v0, GLint v1, GLint v2, GLint v3);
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
typedef void (*nc_PFNGLDRAWBUFFERPROC)(GLenum mode);
typedef void (*nc_PFNGLGETBOOLEANVPROC)(GLenum pname, GLboolean *params);
typedef void (*nc_PFNGLREADBUFFERPROC)(GLenum mode);
typedef void (*nc_PFNGLGETTEXIMAGEPROC)(GLenum target, GLint level, GLenum format,
                                         GLenum type, void *pixels);
typedef void (*nc_PFNGLFINISHPROC)(void);
typedef void (*nc_PFNGLGENRENDERBUFFERSPROC)(GLsizei n, GLuint *ids);
typedef void (*nc_PFNGLDELETERENDERBUFFERSPROC)(GLsizei n, const GLuint *ids);
typedef void (*nc_PFNGLBINDRENDERBUFFERPROC)(GLenum target, GLuint id);
typedef void (*nc_PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC)(GLenum target, GLsizei samples, GLenum format,
                                                           GLsizei width, GLsizei height);
typedef void (*nc_PFNGLFRAMEBUFFERRENDERBUFFERPROC)(GLenum target, GLenum attachment,
                                                  GLenum buffer_target, GLuint id);
typedef void (*nc_PFNGLBLITFRAMEBUFFERPROC)(GLint sx0, GLint sy0, GLint sx1, GLint sy1,
                                          GLint dx0, GLint dy0, GLint dx1, GLint dy1,
                                          GLbitfield mask, GLenum filter);
typedef void (*nc_PFNGLGENFRAMEBUFFERSPROC)(GLsizei n, GLuint *framebuffers);
typedef void (*nc_PFNGLDELETEFRAMEBUFFERSPROC)(GLsizei n, const GLuint *framebuffers);
typedef void (*nc_PFNGLBINDFRAMEBUFFERPROC)(GLenum target, GLuint framebuffer);
typedef void (*nc_PFNGLFRAMEBUFFERTEXTURE2DPROC)(GLenum target, GLenum attachment,
                                                 GLenum textarget, GLuint texture, GLint level);
typedef GLenum (*nc_PFNGLCHECKFRAMEBUFFERSTATUSPROC)(GLenum target);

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
#ifdef NC_GL33
    void (*GetFramebufferAttachmentParameteriv)(GLenum target, GLenum attachment,
                                                GLenum pname, GLint *value);
    void (*GenVertexArrays)(GLsizei count, GLuint *arrays);
    void (*BindVertexArray)(GLuint array);
    void (*DeleteVertexArrays)(GLsizei count, const GLuint *arrays);
#endif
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
    nc_PFNGLISBUFFERPROC IsBuffer;
    nc_PFNGLISTEXTUREPROC IsTexture;
    nc_PFNGLGENERATEMIPMAPPROC GenerateMipmap;
    nc_PFNGLDEPTHMASKPROC DepthMask;
    nc_PFNGLCULLFACEPROC CullFace;
    nc_PFNGLSTENCILFUNCPROC StencilFunc;
    nc_PFNGLSTENCILOPPROC StencilOp;
    nc_PFNGLSTENCILMASKPROC StencilMask;
    nc_PFNGLVERTEXATTRIBDIVISORPROC VertexAttribDivisor;
    nc_PFNGLDRAWELEMENTSINSTANCEDPROC DrawElementsInstanced;
    nc_PFNGLACTIVETEXTUREPROC ActiveTexture;
    nc_PFNGLCOMPRESSEDTEXIMAGE2DPROC CompressedTexImage2D;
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
    nc_PFNGLBINDATTRIBLOCATIONPROC BindAttribLocation;
    nc_PFNGLLINKPROGRAMPROC LinkProgram;
    nc_PFNGLGETPROGRAMIVPROC GetProgramiv;
    nc_PFNGLGETPROGRAMINFOLOGPROC GetProgramInfoLog;
    nc_PFNGLUSEPROGRAMPROC UseProgram;
    nc_PFNGLGETUNIFORMLOCATIONPROC GetUniformLocation;
    nc_PFNGLUNIFORM1IPROC Uniform1i;
    nc_PFNGLUNIFORM2IPROC Uniform2i;
    nc_PFNGLUNIFORM3IPROC Uniform3i;
    nc_PFNGLUNIFORM4IPROC Uniform4i;
    nc_PFNGLUNIFORM1FPROC Uniform1f;
    nc_PFNGLUNIFORM2FPROC Uniform2f;
    nc_PFNGLUNIFORM3FPROC Uniform3f;
    nc_PFNGLUNIFORM4FPROC Uniform4f;
    nc_PFNGLUNIFORM1FVPROC Uniform1fv;
    nc_PFNGLUNIFORM3FVPROC Uniform3fv;
    nc_PFNGLUNIFORM4FVPROC Uniform4fv;
    nc_PFNGLUNIFORMMATRIX4FVPROC UniformMatrix4fv;
    nc_PFNGLREADPIXELSPROC ReadPixels;
    nc_PFNGLDRAWBUFFERPROC DrawBuffer;
    nc_PFNGLREADBUFFERPROC ReadBuffer;
    nc_PFNGLGETBOOLEANVPROC GetBooleanv;
    nc_PFNGLGETTEXIMAGEPROC GetTexImage;
    nc_PFNGLFINISHPROC Finish;
    nc_PFNGLGENRENDERBUFFERSPROC GenRenderbuffers;
    nc_PFNGLDELETERENDERBUFFERSPROC DeleteRenderbuffers;
    nc_PFNGLBINDRENDERBUFFERPROC BindRenderbuffer;
    nc_PFNGLRENDERBUFFERSTORAGEMULTISAMPLEPROC RenderbufferStorageMultisample;
    nc_PFNGLFRAMEBUFFERRENDERBUFFERPROC FramebufferRenderbuffer;
    nc_PFNGLBLITFRAMEBUFFERPROC BlitFramebuffer;
    nc_PFNGLGENFRAMEBUFFERSPROC GenFramebuffers;
    nc_PFNGLDELETEFRAMEBUFFERSPROC DeleteFramebuffers;
    nc_PFNGLBINDFRAMEBUFFERPROC BindFramebuffer;
    nc_PFNGLFRAMEBUFFERTEXTURE2DPROC FramebufferTexture2D;
    nc_PFNGLCHECKFRAMEBUFFERSTATUSPROC CheckFramebufferStatus;
} NcGl;

extern NcGl nc_gl; // all functions, filled by nc__gl_load()

bool nc__gl_load(void);
void nc__gl_resume_3d(void);
unsigned int nc__gl_compile_shaders(const char *vertex_src, const char *fragment_src,
                                    const char *name);

#define NC_QUERY(type, field, name, params, args) type nc__glop_##field params;
#define NC_CMD(field, name, params, args) NC_QUERY(void, field, name, params, args)
#include "nc_gfx_api.h"
#undef NC_CMD
#undef NC_QUERY

#endif // NC_GL_H
