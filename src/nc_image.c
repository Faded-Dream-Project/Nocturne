/*
    nc_image.c - CPU-side images: load, generate, copy, paint, capture

    stb_image decodes; stb_image_write saves screenshots.
*/

#include "nc_internal.h"

#include <stdio.h>
#include <stdlib.h>

#define STB_IMAGE_IMPLEMENTATION
#define STBI_NO_HDR          // keep the decoder lean; HDR is exotic for games
#define STBI_NO_PIC
#define STBI_NO_PNM
#include "stb_image.h"

#define STB_IMAGE_WRITE_IMPLEMENTATION
#include "stb_image_write.h"

//----------------------------------------------------------------------------------
// Loading and generation
//----------------------------------------------------------------------------------

NcImage nc_load_image_from_memory(const unsigned char *data, int bytes)
{
    NcImage img = {0};
    if (!data || bytes <= 0)
        return img;
    img.pixels = (NcColor *)stbi_load_from_memory(data, bytes, &img.width, &img.height, NULL, 4);
    if (!img.pixels)
        return (NcImage){0};
    img.channels = 4;
    return img;
}

NcImage nc_load_image(const char *path)
{
    NcImage img = {0};
    if (path == NULL)
    {
        nc_log(NC_LOG_ERROR, "nc_load_image: path is NULL");
        return img;
    }

    int width = 0, height = 0, channels = 0;
    unsigned char *data = stbi_load(path, &width, &height, &channels, 4);
    if (data == NULL)
    {
        nc_log(NC_LOG_ERROR, "nc_load_image: %s (%s)", path, stbi_failure_reason());
        return img;
    }

    img.width = width;
    img.height = height;
    img.channels = 4;
    img.pixels = (NcColor *)data;
    return img;
}

NcImage nc_gen_image_color(int width, int height, NcColor color)
{
    NcImage img = {0};
    if (width <= 0 || height <= 0)
    {
        nc_log(NC_LOG_ERROR, "nc_gen_image_color: invalid size %dx%d", width, height);
        return img;
    }

    img.width = width;
    img.height = height;
    img.channels = 4;
    img.pixels = (NcColor *)malloc((size_t)width * (size_t)height * sizeof(NcColor));
    if (img.pixels == NULL)
    {
        nc_log(NC_LOG_ERROR, "nc_gen_image_color: out of memory for %dx%d", width, height);
        img.width = img.height = 0;
        return img;
    }

    for (int i = 0; i < width * height; i++)
        img.pixels[i] = color;
    return img;
}

NcImage nc_image_copy(NcImage image)
{
    NcImage out = {0};
    if (image.pixels == NULL || image.width <= 0 || image.height <= 0)
        return out;

    out.width = image.width;
    out.height = image.height;
    out.channels = image.channels;
    out.pixels = (NcColor *)malloc((size_t)image.width * (size_t)image.height * sizeof(NcColor));
    if (out.pixels == NULL)
    {
        nc_log(NC_LOG_ERROR, "nc_image_copy: out of memory");
        return out;
    }
    memcpy(out.pixels, image.pixels, (size_t)image.width * image.height * sizeof(NcColor));
    return out;
}

void nc_image_draw_pixel(NcImage *image, int x, int y, NcColor color)
{
    if (image == NULL || image->pixels == NULL)
        return;
    if (x < 0 || y < 0 || x >= image->width || y >= image->height)
        return;
    image->pixels[y * image->width + x] = color;
}

void nc_unload_image(NcImage image)
{
    free(image.pixels); // stb uses malloc-compatible allocators
}

//----------------------------------------------------------------------------------
// Screen capture
//----------------------------------------------------------------------------------

NcImage nc_load_image_from_screen(void)
{
    NcImage img = {0};
    if (!nc.ready)
        return img;

    // Pending draws have to reach the framebuffer before we read it.
    nc__flush_batch();

    // The current target: an offscreen render texture when one is bound,
    // else the window framebuffer.
    img.width = nc.fb_width;
    img.height = nc.fb_height;
    nc__target_size(&img.width, &img.height);
    img.channels = 4;
    img.pixels = (NcColor *)malloc((size_t)img.width * (size_t)img.height * sizeof(NcColor));
    if (img.pixels == NULL)
    {
        nc_log(NC_LOG_ERROR, "nc_load_image_from_screen: out of memory");
        img.width = img.height = 0;
        return img;
    }

    nc__read_pixels_rgba(0, 0, img.width, img.height, img.pixels);
    return img;
}

void nc_take_screenshot(const char *path)
{
    if (!nc.ready || path == NULL)
        return;

    // The batch must be flushed before reading back the framebuffer.
    nc__flush_batch();

    NcImage img = nc_load_image_from_screen();
    if (img.pixels == NULL)
        return;

    if (!stbi_write_png(path, img.width, img.height, 4, img.pixels, img.width * 4))
        nc_log(NC_LOG_ERROR, "nc_take_screenshot: could not write %s", path);
    else
        nc_log(NC_LOG_INFO, "screenshot saved: %s", path);

    nc_unload_image(img);
}
