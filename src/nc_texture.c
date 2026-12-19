/*
    nc_texture.c - GPU textures: upload, filter, unload, the 1x1 white fallback
*/

#include "nc_internal.h"
#include "nc_gl.h"
#include "nc_gfx.h"

#include <stdlib.h>

//----------------------------------------------------------------------------------
// Upload helper shared by image/font modules
//----------------------------------------------------------------------------------

unsigned int nc__glop_upload_texture_rgba(const void *pixels, int width, int height,
                                     NcTextureFilter filter)
{
    if (pixels == NULL || width <= 0 || height <= 0)
        return 0;

    unsigned int id = 0;
    nc_gl.GenTextures(1, &id);
    nc_gl.BindTexture(GL_TEXTURE_2D, id);

    int gl_filter = (filter == NC_FILTER_POINT) ? GL_NEAREST : GL_LINEAR;
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, gl_filter);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, gl_filter);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);

    nc_gl.TexImage2D(GL_TEXTURE_2D, 0, GL_RGBA8, width, height, 0, GL_RGBA, GL_UNSIGNED_BYTE, pixels);
    return id;
}

//----------------------------------------------------------------------------------
// Public texture API
//----------------------------------------------------------------------------------

void nc__glop_unload_texture(NcTexture texture)
{
    if (texture.id == 0)
        return;
    if (!nc__texture_token_live(&texture))
    {
        nc_log(NC_LOG_WARNING, "nc_unload_texture: texture was already unloaded");
        return;
    }
    nc__texture_token_retire(&texture);
    if (nc.ready)
    {
        nc__flush_batch(); // a pending batch may still reference it
        nc_gl.DeleteTextures(1, &texture.id);
    }
}

// Changing sampler state must not change earlier draws still in the batch.
static bool nc__bind_sampler(NcTexture texture)
{
    if (!nc.ready || !texture.id || !nc_gl.IsTexture(texture.id))
        return false;
    nc__flush_batch();
    nc_gl.BindTexture(GL_TEXTURE_2D, texture.id);
    return true;
}

void nc__glop_set_texture_filter(NcTexture texture, NcTextureFilter filter)
{
    if (filter < NC_FILTER_POINT || filter > NC_FILTER_TRILINEAR || !nc__bind_sampler(texture))
        return;
    int mag = (filter == NC_FILTER_POINT) ? GL_NEAREST : GL_LINEAR;
    int min_filter = (filter == NC_FILTER_TRILINEAR && texture.mipmaps > 1)
                     ? GL_LINEAR_MIPMAP_LINEAR : mag;
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, min_filter);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, mag);
}

void nc__glop_set_texture_wrap(NcTexture texture, NcTextureWrap wrap)
{
    static const int modes[] = { GL_CLAMP_TO_EDGE, GL_REPEAT, GL_MIRRORED_REPEAT };
    if (wrap < NC_WRAP_CLAMP || wrap > NC_WRAP_MIRROR || !nc__bind_sampler(texture))
        return;
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, modes[wrap]);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, modes[wrap]);
}

// Isolate upload failures from earlier errors. Bound retries on a lost context.
static void nc__clear_texture_errors(void)
{
    for (int i = 0; i < 16; i++)
        if (nc_gl.GetError() == 0)
            break;
}

bool nc__glop_generate_texture_mipmaps(NcTexture *texture)
{
    if (!texture || texture->format != NC_PIXELFORMAT_RGBA8 || texture->width <= 0 || texture->height <= 0 || !nc__bind_sampler(*texture))
        return false;

    nc__clear_texture_errors();
    nc_gl.GenerateMipmap(GL_TEXTURE_2D);
    if (nc_gl.GetError() != 0)
        return false;

    int size = texture->width > texture->height ? texture->width : texture->height;
    texture->mipmaps = 1;
    for (; size > 1; size /= 2)
        texture->mipmaps++;
    return true;
}

int nc__glop_set_texture_anisotropy(NcTexture texture, int level)
{
    if (!nc__bind_sampler(texture))
        return 0;
#ifdef NC_NATIVE
    const char *extensions = (const char *)nc_gl.GetString(0x1F03 /* GL_EXTENSIONS */);
    if (!extensions || !strstr(extensions, "GL_EXT_texture_filter_anisotropic"))
        return 1;
#else
    if (!glfwExtensionSupported("GL_EXT_texture_filter_anisotropic") &&
        !glfwExtensionSupported("GL_ARB_texture_filter_anisotropic"))
        return 1;

#endif
    GLint limit = 1;
    nc_gl.GetIntegerv(GL_MAX_TEXTURE_MAX_ANISOTROPY_EXT, &limit);
    int actual = level < 1 ? 1 : (level > limit ? limit : level);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_ANISOTROPY_EXT, actual);
    return actual;
}

// Block-compressed images are already encoded by the asset pipeline.
// Query driver support rather than assuming a format from the platform.
static GLenum nc__block_format(NcPixelFormat format)
{
    switch (format)
    {
    case NC_PIXELFORMAT_BC1_RGB: return GL_COMPRESSED_RGB_S3TC_DXT1_EXT;
    case NC_PIXELFORMAT_BC3_RGBA: return GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;
    case NC_PIXELFORMAT_ETC2_RGB: return GL_COMPRESSED_RGB8_ETC2;
    case NC_PIXELFORMAT_ETC2_RGBA: return GL_COMPRESSED_RGBA8_ETC2_EAC;
    case NC_PIXELFORMAT_ASTC_4X4_RGBA: return GL_COMPRESSED_RGBA_ASTC_4x4_KHR;
    default: return 0;
    }
}

bool nc__glop_is_texture_format_supported(NcPixelFormat format)
{
    if (!nc.ready)
        return false;
    if (format == NC_PIXELFORMAT_RGBA8)
        return true;
    GLenum wanted = nc__block_format(format);
    if (!wanted)
        return false;
    GLint count = 0;
    nc_gl.GetIntegerv(GL_NUM_COMPRESSED_TEXTURE_FORMATS, &count);
    if (count < 1 || (size_t)count > SIZE_MAX / sizeof(GLint))
        return false;
    GLint *formats = malloc((size_t)count * sizeof(*formats));
    if (!formats)
        return false;
    nc_gl.GetIntegerv(GL_COMPRESSED_TEXTURE_FORMATS, formats);
    bool found = false;
    for (int i = 0; i < count; i++)
        if ((GLenum)formats[i] == wanted)
            found = true;
    free(formats);
    return found;
}

NcTexture nc__glop_load_compressed_texture(const void *data, int bytes, int width, int height,
                                     NcPixelFormat format)
{
    NcTexture out = {0};
    GLenum block = nc__block_format(format);
    if (!nc.ready || !data || !block || width <= 0 || height <= 0 || bytes <= 0)
        return out;

    int stride = (format == NC_PIXELFORMAT_BC1_RGB || format == NC_PIXELFORMAT_ETC2_RGB) ? 8 : 16;
    int64_t cols = ((int64_t)width + 3) / 4;
    int64_t rows = ((int64_t)height + 3) / 4;
    if (cols * rows * stride != bytes || !nc_is_texture_format_supported(format))
        return out;
    GLint limit = 0;
    nc_gl.GetIntegerv(GL_MAX_TEXTURE_SIZE, &limit);
    if (width > limit || height > limit)
        return out;

    nc__clear_texture_errors();
    nc_gl.GenTextures(1, &out.id);
    if (!out.id)
        return out;
    nc_gl.BindTexture(GL_TEXTURE_2D, out.id);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    nc_gl.CompressedTexImage2D(GL_TEXTURE_2D, 0, block, width, height, 0, bytes, data);
    if (nc_gl.GetError())
    {
        nc_gl.DeleteTextures(1, &out.id);
        return (NcTexture){0};
    }
    out.width = width;
    out.height = height;
    out.mipmaps = 1;
    out.format = format;
    out.token = nc__texture_mint_token(out);
    return out;
}

NcCubemap nc__glop_load_cubemap(const NcImage faces[6])
{
    NcCubemap sky = {0};
    if (!nc.ready || !faces || faces[0].width <= 0)
        return sky;
    int size = faces[0].width;
    for (int i = 0; i < 6; i++)
        if (faces[i].width != size || faces[i].height != size ||
            faces[i].channels != 4 || !faces[i].pixels)
            return sky;
    GLint limit = 0;
    nc_gl.GetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &limit);
    if (size > limit)
        return sky;

    nc__clear_texture_errors();
    nc_gl.GenTextures(1, &sky.id);
    if (!sky.id)
        return sky;
    nc_gl.BindTexture(GL_TEXTURE_CUBE_MAP, sky.id);
    for (int i = 0; i < 6; i++)
        nc_gl.TexImage2D(GL_TEXTURE_CUBE_MAP_POSITIVE_X + i, 0, GL_RGBA8, size, size, 0,
                         GL_RGBA, GL_UNSIGNED_BYTE, faces[i].pixels);
    nc_gl.TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    nc_gl.TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    nc_gl.TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    nc_gl.TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    nc_gl.TexParameteri(GL_TEXTURE_CUBE_MAP, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    nc_gl.BindTexture(GL_TEXTURE_CUBE_MAP, 0);
    if (nc_gl.GetError())
    {
        nc_gl.DeleteTextures(1, &sky.id);
        return (NcCubemap){0};
    }
    sky.size = size;
    return sky;
}

void nc__glop_unload_cubemap(NcCubemap cubemap)
{
    if (!nc.ready || !cubemap.id)
        return;
    nc__flush_batch();
    nc_gl.DeleteTextures(1, &cubemap.id);
}
