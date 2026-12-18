/*
    nc_font.c - TTF/OTF baking and text rendering

    Fonts are baked once at load time: stb_truetype rasterizes the requested
    codepoints into a single grayscale atlas, which is uploaded as a texture
    with white pixels and alpha coverage. Drawing text then means emitting one
    textured quad per glyph through the 2D batch renderer.

    Conventions (shared with the built-in font):
      - xoffset: glyph left edge relative to the text cursor
      - yoffset: glyph top edge relative to the top of the text line
      - xadvance: cursor movement after the glyph
      - kerning is not applied (planned; fonts at small sizes still look fine)
*/

#include "nc_internal.h"
#include "nc_gl.h"

#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

// Generated atlas for the built-in font (tools/gen_default_font.py).
#include "nc_default_font.h"

//----------------------------------------------------------------------------------
// UTF-8 decoding and glyph lookup
//----------------------------------------------------------------------------------

// Decode one codepoint; returns the next position, or NULL on invalid input.
static const char *nc__utf8_next(const char *s, int *codepoint)
{
    unsigned char c = (unsigned char)*s;
    if (c < 0x80)
    {
        *codepoint = c;
        return s + 1;
    }

    int extra = 0;
    int value = 0;
    if ((c & 0xE0) == 0xC0) { extra = 1; value = c & 0x1F; }
    else if ((c & 0xF0) == 0xE0) { extra = 2; value = c & 0x0F; }
    else if ((c & 0xF8) == 0xF0) { extra = 3; value = c & 0x07; }
    else
        return NULL; // invalid lead byte

    for (int i = 0; i < extra; i++)
    {
        unsigned char cc = (unsigned char)s[1 + i];
        if ((cc & 0xC0) != 0x80)
            return NULL;
        value = (value << 6) | (cc & 0x3F);
    }
    if (value > 0x10FFFF)
        return NULL;

    *codepoint = value;
    return s + 1 + extra;
}

static const NcGlyph *nc__font_find_glyph(const NcFont *font, int codepoint)
{
    int lo = 0, hi = font->glyph_count - 1;
    while (lo <= hi)
    {
        int mid = (lo + hi) / 2;
        if (font->glyphs[mid].codepoint == codepoint)
            return &font->glyphs[mid];
        if (font->glyphs[mid].codepoint < codepoint)
            lo = mid + 1;
        else
            hi = mid - 1;
    }
    return NULL;
}

//----------------------------------------------------------------------------------
// Font baking
//----------------------------------------------------------------------------------

static int nc__compare_codepoints(const void *a, const void *b)
{
    return *(const int *)a - *(const int *)b;
}

NcFont nc_load_font_ex(const char *path, int size, const int *codepoints, int count)
{
    NcFont font = {0};
    if (path == NULL || size <= 0 || codepoints == NULL || count <= 0)
    {
        nc_log(NC_LOG_ERROR, "nc_load_font_ex: invalid arguments");
        return font;
    }
    if (!nc.ready)
    {
        nc_log(NC_LOG_ERROR, "nc_load_font_ex: no window is open");
        return font;
    }

    unsigned char *ttf = nc__read_file(path, NULL);
    if (ttf == NULL)
        return font;

    // Unique sorted codepoints (the binary search requires order).
    int *cps = (int *)malloc((size_t)count * sizeof(int));
    if (cps == NULL)
    {
        free(ttf);
        nc_log(NC_LOG_ERROR, "nc_load_font_ex: out of memory");
        return font;
    }
    memcpy(cps, codepoints, (size_t)count * sizeof(int));
    qsort(cps, (size_t)count, sizeof(int), nc__compare_codepoints);
    int unique = 1;
    for (int i = 1; i < count; i++)
        if (cps[i] != cps[unique - 1])
            cps[unique++] = cps[i];

    stbtt_fontinfo info;
    if (!stbtt_InitFont(&info, ttf, 0))
    {
        nc_log(NC_LOG_ERROR, "nc_load_font_ex: %s is not a valid TTF/OTF font", path);
        free(cps);
        free(ttf);
        return font;
    }

    // Baseline distance, needed to convert stbtt's baseline-relative
    // offsets into our "from the top of the line" convention.
    int ascent = 0, descent = 0, line_gap = 0;
    stbtt_GetFontVMetrics(&info, &ascent, &descent, &line_gap);
    (void)line_gap;
    float scale = stbtt_ScaleForPixelHeight(&info, size);
    float ascent_px = (float)ascent * scale;

    // One single-codepoint range each, so any codepoint set is possible.
    stbtt_pack_range *ranges = (stbtt_pack_range *)malloc((size_t)unique * sizeof(stbtt_pack_range));
    stbtt_packedchar *chars = (stbtt_packedchar *)malloc((size_t)unique * sizeof(stbtt_packedchar));
    NcGlyph *glyphs = (NcGlyph *)malloc((size_t)unique * sizeof(NcGlyph));
    unsigned char *bitmap = NULL;
    NcColor *pixels = NULL;
    if (ranges == NULL || chars == NULL || glyphs == NULL)
    {
        nc_log(NC_LOG_ERROR, "nc_load_font_ex: out of memory");
        goto cleanup;
    }
    for (int i = 0; i < unique; i++)
    {
        ranges[i].first_unicode_codepoint_in_range = cps[i];
        ranges[i].array_of_unicode_codepoints = NULL;
        ranges[i].num_chars = 1;
        ranges[i].chardata_for_range = &chars[i];
        ranges[i].font_size = (float)size;
    }

    // Try progressively bigger atlases until everything fits.
    // stbtt_PackFontRanges reports success/failure (not a count), so treat
    // any non-zero result as "all packed".
    int atlas_w = 256, atlas_h = 128;
    int packed = 0;
    for (int attempt = 0; attempt < 4; attempt++)
    {
        bitmap = (unsigned char *)malloc((size_t)atlas_w * atlas_h);
        if (bitmap == NULL)
            break;
        stbtt_pack_context pc;
        if (stbtt_PackBegin(&pc, bitmap, atlas_w, atlas_h, 0, 1, NULL))
        {
            packed = stbtt_PackFontRanges(&pc, ttf, 0, ranges, unique);
            stbtt_PackEnd(&pc);
        }
        if (packed != 0)
            break;
        free(bitmap);
        bitmap = NULL;
        atlas_w *= 2;
        atlas_h *= 2;
    }

    if (bitmap == NULL || packed == 0)
    {
        nc_log(NC_LOG_ERROR, "nc_load_font_ex: glyphs did not fit in the atlas (%s)", path);
        goto cleanup;
    }

    // Expand grayscale to white RGBA.
    pixels = (NcColor *)malloc((size_t)atlas_w * atlas_h * sizeof(NcColor));
    if (pixels == NULL)
    {
        nc_log(NC_LOG_ERROR, "nc_load_font_ex: out of memory");
        goto cleanup;
    }
    for (int i = 0; i < atlas_w * atlas_h; i++)
    {
        pixels[i].r = 255;
        pixels[i].g = 255;
        pixels[i].b = 255;
        pixels[i].a = bitmap[i];
    }

    for (int i = 0; i < unique; i++)
    {
        glyphs[i].codepoint = cps[i];
        glyphs[i].rect.x = (float)chars[i].x0;
        glyphs[i].rect.y = (float)chars[i].y0;
        glyphs[i].rect.width = (float)(chars[i].x1 - chars[i].x0);
        glyphs[i].rect.height = (float)(chars[i].y1 - chars[i].y0);
        glyphs[i].xadvance = (int)(chars[i].xadvance + 0.5f);
        glyphs[i].xoffset = (int)chars[i].xoff;
        glyphs[i].yoffset = (int)(ascent_px + chars[i].yoff + 0.5f);
    }

    font.texture.id = nc__upload_texture_rgba(pixels, atlas_w, atlas_h, NC_FILTER_LINEAR);
    font.texture.width = atlas_w;
    font.texture.height = atlas_h;
    font.texture.mipmaps = 1;
    font.texture.format = NC_PIXELFORMAT_RGBA8;
    font.base_size = size;
    font.glyphs = glyphs;
    font.glyph_count = unique;
    glyphs = NULL; // ownership moved to the font

cleanup:
    free(pixels);
    free(bitmap);
    free(glyphs);
    free(chars);
    free(ranges);
    free(cps);
    free(ttf);
    return font;
}

NcFont nc_load_font(const char *path, int size)
{
    int ascii[95];
    for (int i = 0; i < 95; i++)
        ascii[i] = 32 + i;
    return nc_load_font_ex(path, size, ascii, 95);
}

//----------------------------------------------------------------------------------
// Built-in font (baked from DejaVu Sans; see tools/gen_default_font.py)
//----------------------------------------------------------------------------------

static NcFont nc__default_font = {0};

NcFont nc_load_font_default(void)
{
    if (nc__default_font.texture.id != 0)
        return nc__default_font; // load once, share
    if (!nc.ready)
    {
        // The draw-text paths already handle "not even a default font";
        // the important part is not touching the GL table with a
        // failed/missing window (it would be all NULL).
        nc_log(NC_LOG_ERROR, "nc_load_font_default: no window is open");
        return nc__default_font;
    }

    int w = NC_DEFAULT_FONT_ATLAS_W;
    int h = NC_DEFAULT_FONT_ATLAS_H;
    NcColor *pixels = (NcColor *)malloc((size_t)w * h * sizeof(NcColor));
    if (pixels == NULL)
        return nc__default_font;

    for (int i = 0; i < w * h; i++)
    {
        pixels[i].r = 255;
        pixels[i].g = 255;
        pixels[i].b = 255;
        pixels[i].a = NC_DEFAULT_FONT_PIXELS[i];
    }

    nc__default_font.texture.id = nc__upload_texture_rgba(pixels, w, h, NC_FILTER_LINEAR);
    nc__default_font.texture.width = w;
    nc__default_font.texture.height = h;
    nc__default_font.texture.mipmaps = 1;
    nc__default_font.texture.format = NC_PIXELFORMAT_RGBA8;
    nc__default_font.base_size = NC_DEFAULT_FONT_SIZE;
    nc__default_font.glyphs = NC_DEFAULT_FONT_GLYPHS;
    nc__default_font.glyph_count = NC_DEFAULT_FONT_GLYPH_COUNT;
    free(pixels);
    return nc__default_font;
}

void nc_unload_font(NcFont font)
{
    if (font.texture.id == 0)
        return;
    if (font.texture.id == nc__default_font.texture.id)
        return; // the built-in font is shared; keep it

    nc_unload_texture(font.texture);
    free(font.glyphs);
}

//----------------------------------------------------------------------------------
// Text rendering
//----------------------------------------------------------------------------------

// Formatted text lands here before being split into glyph quads.
static char nc__text_buffer[2048];

// The public variadic functions carry the printf format-attribute; this
// helper works on the already-va_list'ed arguments.
static void nc__draw_text_impl(NcFont font, int x, int y, float size, float spacing,
                               NcColor color, const char *fmt, va_list args)
{
    if (font.base_size <= 0)
        font = nc_load_font_default();
    if (font.base_size <= 0)
        return; // not even a default font (no window)

    vsnprintf(nc__text_buffer, sizeof(nc__text_buffer), fmt, args);

    float k = size / (float)font.base_size;
    float cursor_x = (float)x;
    float cursor_y = (float)y;
    float tw = (float)font.texture.width;
    float th = (float)font.texture.height;

    const char *s = nc__text_buffer;
    while (*s)
    {
        int cp = '?';
        const char *next = nc__utf8_next(s, &cp);
        if (next == NULL)
        {
            cp = (unsigned char)*s; // fall back to latin-1 byte
            next = s + 1;
        }
        s = next;

        if (cp == '\n')
        {
            cursor_x = (float)x;
            cursor_y += size;
            continue;
        }

        const NcGlyph *g = nc__font_find_glyph(&font, cp);
        if (g == NULL)
            g = nc__font_find_glyph(&font, '?');
        if (g == NULL)
        {
            cursor_x += size * 0.5f + spacing;
            continue;
        }

        if (g->rect.width > 0.0f && g->rect.height > 0.0f)
        {
            float dx = cursor_x + g->xoffset * k;
            float dy = cursor_y + g->yoffset * k;
            float dw = g->rect.width * k;
            float dh = g->rect.height * k;
            float u0 = g->rect.x / tw;
            float v0 = g->rect.y / th;
            float u1 = (g->rect.x + g->rect.width) / tw;
            float v1 = (g->rect.y + g->rect.height) / th;

            NcVertex2D v[4] = {
                nc__vert(dx, dy, color, u0, v0),
                nc__vert(dx + dw, dy, color, u1, v0),
                nc__vert(dx + dw, dy + dh, color, u1, v1),
                nc__vert(dx, dy + dh, color, u0, v1),
            };
            nc__batch_quad(font.texture.id, v);
        }

        // Tab stops every 4 spaces; anything else just advances.
        if (cp == '\t')
        {
            const NcGlyph *space = nc__font_find_glyph(&font, ' ');
            float sw = space ? space->xadvance * k : size * 0.5f;
            cursor_x += sw * 4.0f + spacing;
        }
        else
        {
            cursor_x += g->xadvance * k + spacing;
        }
    }
}

void nc_draw_text(int x, int y, NcColor color, const char *fmt, ...)
{
    NcFont font = nc_load_font_default();
    if (font.base_size <= 0)
        return;
    va_list args;
    va_start(args, fmt);
    nc__draw_text_impl(font, x, y, (float)font.base_size, 0.0f, color, fmt, args);
    va_end(args);
}

void nc_draw_text_ex(NcFont font, int x, int y, float size, float spacing,
                     NcColor color, const char *fmt, ...)
{
    va_list args;
    va_start(args, fmt);
    nc__draw_text_impl(font, x, y, size, spacing, color, fmt, args);
    va_end(args);
}

//----------------------------------------------------------------------------------
// Measuring
//----------------------------------------------------------------------------------

// Walk the string like nc__draw_text_impl, without drawing.
static void nc__measure_impl(NcFont font, const char *text, float size, float spacing,
                             float *out_width, float *out_height)
{
    if (font.base_size <= 0)
        font = nc_load_font_default();
    if (font.base_size <= 0 || text == NULL)
    {
        *out_width = *out_height = 0.0f;
        return;
    }

    float k = size / (float)font.base_size;
    float cursor_x = 0.0f;
    float max_x = 0.0f;
    int lines = 1;

    const char *s = text;
    while (*s)
    {
        int cp = '?';
        const char *next = nc__utf8_next(s, &cp);
        if (next == NULL)
        {
            cp = (unsigned char)*s;
            next = s + 1;
        }
        s = next;

        if (cp == '\n')
        {
            if (cursor_x > max_x)
                max_x = cursor_x;
            cursor_x = 0.0f;
            lines++;
            continue;
        }

        const NcGlyph *g = nc__font_find_glyph(&font, cp);
        if (g == NULL)
            g = nc__font_find_glyph(&font, '?');
        if (g == NULL)
        {
            cursor_x += size * 0.5f + spacing;
            continue;
        }
        cursor_x += g->xadvance * k + spacing;
    }
    if (cursor_x > max_x)
        max_x = cursor_x;

    *out_width = max_x - (lines > 0 ? 0.0f : 0.0f);
    if (spacing > 0.0f)
        *out_width -= spacing; // no trailing spacing on the last glyph
    *out_height = (float)lines * size;
}

int nc_measure_text(const char *text, float size)
{
    NcFont font = nc_load_font_default();
    float w = 0.0f, h = 0.0f;
    nc__measure_impl(font, text, size, 0.0f, &w, &h);
    return (int)(w + 0.5f);
}

NcVec2 nc_measure_text_ex(NcFont font, const char *text, float size, float spacing)
{
    NcVec2 out = { 0.0f, 0.0f };
    nc__measure_impl(font, text, size, spacing, &out.x, &out.y);
    return out;
}
