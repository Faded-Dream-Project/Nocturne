/*
    nc_texture.c - GPU textures: upload, filter, unload, the 1x1 white fallback
*/

#include "nc_internal.h"

//----------------------------------------------------------------------------------
// Upload helper shared by image/font modules
//----------------------------------------------------------------------------------

unsigned int nc__upload_texture_rgba(const void *pixels, int width, int height,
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

NcTexture nc_load_texture(const char *path)
{
    NcTexture tex = {0};
    if (!nc.ready)
    {
        nc_log(NC_LOG_ERROR, "nc_load_texture: no window is open");
        return tex;
    }

    NcImage img = nc_load_image(path);
    if (img.pixels == NULL)
        return tex;

    tex = nc_load_texture_from_image(img);
    nc_unload_image(img);
    return tex;
}

NcTexture nc_load_texture_from_image(NcImage image)
{
    NcTexture tex = {0};
    if (!nc.ready || image.pixels == NULL || image.width <= 0 || image.height <= 0)
        return tex;

    tex.id = nc__upload_texture_rgba(image.pixels, image.width, image.height, NC_FILTER_LINEAR);
    tex.width = image.width;
    tex.height = image.height;
    tex.mipmaps = 1;
    tex.format = NC_PIXELFORMAT_RGBA8;
    return tex;
}

void nc_unload_texture(NcTexture texture)
{
    if (texture.id != 0 && nc.ready)
    {
        nc__flush_batch(); // a pending batch may still reference it
        nc_gl.DeleteTextures(1, &texture.id);
    }
}

void nc_set_texture_filter(NcTexture texture, NcTextureFilter filter)
{
    if (texture.id == 0 || !nc.ready)
        return;
    nc__flush_batch();
    nc_gl.BindTexture(GL_TEXTURE_2D, texture.id);
    int gl_filter = (filter == NC_FILTER_POINT) ? GL_NEAREST : GL_LINEAR;
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, gl_filter);
    nc_gl.TexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, gl_filter);
}
