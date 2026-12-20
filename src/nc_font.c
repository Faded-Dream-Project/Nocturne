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

static bool nc__scalar(int cp)
{
    return cp >= 0 && cp <= 0x10ffff && !(cp >= 0xd800 && cp <= 0xdfff);
}

int nc_utf8_decode(const char *s, int bytes, int *out)
{
    if (!out || !s || bytes < 1)
        return 0;
    *out = 0xfffd;
    unsigned c = (unsigned char)s[0];
    int n = c < 128 ? 1 : c < 194 ? 0 : c < 224 ? 2 : c < 240 ? 3 : c < 245 ? 4 : 0;
    if (!n || n > bytes)
        return 1;
    int cp = n == 1 ? (int)c : (int)(c & (127u >> n));
    for (int i = 1; i < n; i++)
    {
        unsigned b = (unsigned char)s[i];
        if ((b & 192) != 128)
            return 1;
        cp = (cp << 6) | (int)(b & 63);
    }
    if (!nc__scalar(cp) || (n == 3 && cp < 2048) || (n == 4 && cp < 65536))
        return 1;
    *out = cp;
    return n;
}

int nc_utf8_encode(int cp, char out[5])
{
    if (!out || !nc__scalar(cp))
        return 0;
    int n = cp < 128 ? 1 : cp < 2048 ? 2 : cp < 65536 ? 3 : 4;
    out[n] = 0;
    for (int i = n - 1; i > 0; i--)
    {
        out[i] = (char)(128 | (cp & 63));
        cp >>= 6;
    }
    out[0] = (char)(cp | (n == 1 ? 0 : n == 2 ? 192 : n == 3 ? 224 : 240));
    return n;
}

static const char *nc__utf8_next(const char *s, int *cp)
{
    // A terminating zero cannot be a continuation byte.
    return s + nc_utf8_decode(s, 4, cp);
}

bool nc_utf8_valid(const char *s)
{
    if (!s)
        return false;
    while (*s)
    {
        int cp;
        const char *next = nc__utf8_next(s, &cp);
        if (cp == 0xfffd && next == s + 1)
            return false;
        s = next;
    }
    return true;
}

int nc_utf8_length(const char *s)
{
    int n = 0, cp;
    while (s && *s && n < 2147483647)
    {
        s = nc__utf8_next(s, &cp);
        n++;
    }
    return n;
}

const NcGlyph *nc__font_find_glyph(const NcFont *font, int codepoint)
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
    int x = *(const int *)a, y = *(const int *)b;
    return (x > y) - (x < y);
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

    int supported = 0;
    for (int i = 0; i < unique; i++)
        if (nc__scalar(cps[i]) && stbtt_FindGlyphIndex(&info, cps[i]))
            cps[supported++] = cps[i];
    unique = supported;
    if (!unique)
    {
        free(ttf);
        free(cps);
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

    if (font.mode && !nc__begin_distance(font.texture, font.mode, font.base_size / (size * font.distance_range)))
        return;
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
    if (font.mode)
        nc__end_effect();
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

NcFont nc_load_sdf_font(const char *path, int size, const int *codepoints, int count)
{
    NcFont font = {0};
    if (!nc.ready || !path || !codepoints || count < 1 || count > 65536 || size < 4 || size > 256)
        return font;
    int bytes = 0;
    unsigned char *data = nc__read_file(path, &bytes);
    stbtt_fontinfo info;
    if (!data || bytes < 12 || !stbtt_InitFont(&info, data, 0))
    {
        free(data);
        return font;
    }
    int *sorted = malloc(sizeof(int) * (size_t)count);
    NcGlyph *glyphs = calloc((size_t)count, sizeof(*glyphs));
    int side = 256;
    while (side < 4096 && (double)side * side < (double)count * (size + 16) * (size + 16))
        side *= 2;
    NcImage atlas = nc_gen_image_color(side, side, NC_BLACK);
    if (!sorted || !glyphs || !atlas.pixels)
        goto done;
    memcpy(sorted, codepoints, sizeof(int) * (size_t)count);
    qsort(sorted, count, sizeof(int), nc__compare_codepoints);
    int ascent, x = 1, y = 1, row = 0, used = 0;
    stbtt_GetFontVMetrics(&info, &ascent, NULL, NULL);
    float scale = stbtt_ScaleForPixelHeight(&info, (float)size);
    for (int i = 0; i < count; i++)
    {
        int cp = sorted[i];
        if (!nc__scalar(cp) || (i && sorted[i-1] == cp) || !stbtt_FindGlyphIndex(&info, cp))
            continue;
        int advance, w, h, dx, dy;
        stbtt_GetCodepointHMetrics(&info, cp, &advance, NULL);
        NcGlyph *g = &glyphs[used++];
        g->codepoint = cp;
        g->xadvance = (int)(advance * scale + 0.5f);
        unsigned char *sdf = stbtt_GetCodepointSDF(&info, scale, cp, 6, 128, 24, &w, &h, &dx, &dy);
        if (!sdf)
            continue;
        if (x + w >= side)
        {
            x = 1;
            y += row + 2;
            row = 0;
        }
        if (x + w >= side || y + h >= side)
        {
            stbtt_FreeSDF(sdf, NULL);
            goto done;
        }
        for (int j = 0; j < h; j++)
            for (int k = 0; k < w; k++)
            {
                unsigned char v = sdf[j*w+k];
                atlas.pixels[(y+j)*side+x+k] = (NcColor){v,v,v,255};
            }
        stbtt_FreeSDF(sdf, NULL);
        g->rect = (NcRect){x,y,w,h};
        g->xoffset = dx;
        g->yoffset = dy + (int)(ascent * scale + 0.5f);
        x += w + 2;
        if (h > row)
            row = h;
    }
    if (used)
    {
        font.texture = nc_load_texture_from_image(atlas);
        if (font.texture.id)
        {
            nc_set_texture_filter(font.texture, NC_FILTER_LINEAR);
            font.glyphs = glyphs;
            font.glyph_count = used;
            font.base_size = size;
            font.mode = NC_FONT_SDF;
            font.distance_range = 255.f / 24;
            glyphs = NULL;
        }
    }
done:
    nc_unload_image(atlas);
    free(data);
    free(glyphs);
    free(sorted);
    return font;
}
