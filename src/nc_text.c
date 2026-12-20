#include "nc_internal.h"
#include "../third_party/cjson/cJSON.h"
#include <math.h>
#include <limits.h>
#include <stdlib.h>

static int nc__glyph_order(const void *a, const void *b)
{
    return ((const NcGlyph *)a)->codepoint - ((const NcGlyph *)b)->codepoint;
}

static double nc__metric(cJSON *obj, const char *name)
{
    double v = cJSON_GetNumberValue(cJSON_GetObjectItemCaseSensitive(obj, name));
    return isfinite(v) && fabs(v) <= 2000000 ? v : 0;
}

NcFont nc_load_msdf_font(const char *json_path, const char *image_path)
{
    NcFont font = {0};
    if (!nc.ready || !json_path || !image_path)
        return font;
    int bytes = 0;
    unsigned char *data = nc__read_file(json_path, &bytes);
    if (!data)
        return font;
    cJSON *root = cJSON_ParseWithLength((char *)data, bytes);
    free(data);
    cJSON *atlas = cJSON_GetObjectItem(root, "atlas");
    cJSON *entries = cJSON_GetObjectItem(root, "glyphs");
    int n = cJSON_GetArraySize(entries);
    int size = (int)nc__metric(atlas, "size");
    double range = nc__metric(atlas, "distanceRange");
    double ascent = nc__metric(cJSON_GetObjectItem(root, "metrics"), "ascender");
    const char *origin = cJSON_GetStringValue(cJSON_GetObjectItem(atlas, "yOrigin"));
    bool top = origin && !strcmp(origin, "top");
    if (size < 1 || size > 512 || range <= 0 || !cJSON_IsArray(entries) || n < 1 || n > 1114112)
        goto done;
    font.glyphs = calloc((size_t)n, sizeof(NcGlyph));
    if (!font.glyphs)
        goto done;
    font.texture = nc_load_texture(image_path);
    if (!font.texture.id || font.texture.width != nc__metric(atlas, "width") ||
        font.texture.height != nc__metric(atlas, "height"))
        goto fail;
    cJSON *item;
    cJSON_ArrayForEach(item, entries)
    {
        NcGlyph *g = &font.glyphs[font.glyph_count++];
        g->codepoint = (int)nc__metric(item, "unicode");
        if (g->codepoint < 0 || g->codepoint > 0x10ffff)
            goto fail;
        g->xadvance = (int)round(nc__metric(item, "advance") * size);
        cJSON *a = cJSON_GetObjectItem(item, "atlasBounds");
        cJSON *b = cJSON_GetObjectItem(item, "planeBounds");
        if (!a || !b)
            continue;
        float x = (float)nc__metric(a,"left"), y = (float)nc__metric(a,"top");
        float w = (float)nc__metric(a,"right") - x, h = fabsf(y - (float)nc__metric(a,"bottom"));
        if (!top)
            y = font.texture.height - y;
        if (x < 0 || y < 0 || w <= 0 || h <= 0 || x+w > font.texture.width || y+h > font.texture.height)
            goto fail;
        g->rect = (NcRect){x,y,w,h};
        g->xoffset = (int)round(nc__metric(b,"left") * size);
        g->yoffset = (int)round((ascent + (top ? 1 : -1) * nc__metric(b,"top")) * size);
    }
    qsort(font.glyphs, n, sizeof(NcGlyph), nc__glyph_order);
    font.base_size = size;
    font.distance_range = (float)range;
    font.mode = NC_FONT_MSDF;
    nc_set_texture_filter(font.texture, NC_FILTER_LINEAR);
    goto done;
fail:
    nc_unload_texture(font.texture);
    free(font.glyphs);
    font = (NcFont){0};
done:
    cJSON_Delete(root);
    return font;
}

typedef struct NcRunGlyph {
    const NcFont *font;
    const NcGlyph *glyph;
    const NcTextSpan *span;
    int cp;
    float advance;
} NcRunGlyph;

static void nc__paint_glyph(const NcRunGlyph *r, float x, float y)
{
    const NcGlyph *g = r->glyph;
    if (!g || !g->rect.width || r->cp == '\t')
        return;
    const NcFont *f = r->font;
    float scale = r->span->size / f->base_size;
    NcRect dst = {x + g->xoffset * scale, y + g->yoffset * scale, g->rect.width * scale, g->rect.height * scale};
    if (f->mode && !nc__begin_distance(f->texture, f->mode, 1.f / (scale * f->distance_range)))
        return;
    nc_draw_texture_pro(f->texture, g->rect, dst, (NcVec2){0}, 0, r->span->color);
    if (f->mode)
        nc__end_effect();
}

static NcVec2 nc__layout(const NcTextSpan *spans, int count, NcTextStyle style, NcVec2 origin, bool paint)
{
    NcVec2 extent = {0};
    if (!nc.ready || !spans || count < 1 || style.count < 0 || (style.count && !style.fonts))
        return extent;
    NcFont builtin = {0};
    if (!style.count)
    {
        builtin = nc_load_font_default();
        style.fonts = &builtin;
        style.count = 1;
    }
    int length = 0;
    for (int i = 0; i < count; i++)
    {
        if (!spans[i].text || !isfinite(spans[i].size) || spans[i].size <= 0)
            return extent;
        int n = nc_utf8_length(spans[i].text);
        if (n > INT_MAX - length)
            return extent;
        length += n;
    }
    NcRunGlyph *run = calloc((size_t)length, sizeof(*run));
    if (!run)
        return extent;
    int used = 0;
    for (int i = 0; i < count; i++)
    {
        for (const char *p = spans[i].text; *p;)
        {
            int cp;
            p += nc_utf8_decode(p, 4, &cp);
            if (cp == '\r')
                continue;
            NcRunGlyph *r = run + used++;
            r->span = &spans[i];
            r->cp = cp;
            for (int pass = 0; pass < 2 && !r->glyph; pass++)
                for (int j = 0; j < style.count && !r->glyph; j++)
                {
                    const NcFont *f = style.fonts + j;
                    if (!f->glyphs || f->base_size <= 0)
                        continue;
                    r->font = f;
                    r->glyph = nc__font_find_glyph(f, pass ? '?' : cp == '\t' ? ' ' : cp);
                }
            r->advance = spans[i].size * (r->glyph ? (float)r->glyph->xadvance / r->font->base_size : .5f);
            if (cp == '\t')
                r->advance *= 4;
        }
    }
    for (int start = 0; start < used;)
    {
        int end = start, space = -1;
        float width = 0;
        while (end < used && run[end].cp != '\n')
        {
            if (run[end].cp == ' ' || run[end].cp == '\t')
                space = end;
            if (style.width > 0 && width + run[end].advance > style.width && end > start)
            {
                if (space > start)
                    end = space;
                break;
            }
            width += run[end++].advance;
        }
        width = 0;
        float height = run[start].span->size;
        for (int i = start; i < end; i++)
        {
            width += run[i].advance;
            height = fmaxf(height, run[i].span->size);
        }
        float slack = fmaxf(0, style.width - width);
        float x = origin.x + (style.align == NC_TEXT_CENTER ? slack / 2 : style.align == NC_TEXT_RIGHT ? slack : 0);
        if (paint)
            for (int i = start; i < end; i++)
            {
                nc__paint_glyph(run+i, x, origin.y + extent.y + height - run[i].span->size);
                x += run[i].advance;
            }
        extent.x = fmaxf(width, extent.x);
        extent.y += height;
        start = end;
        if (start < used && run[start].cp == '\n')
        {
            start++;
            if (start == used)
                extent.y += height + style.line_spacing;
        }
        else
            while (start < used && (run[start].cp == ' ' || run[start].cp == '\t'))
                start++;
        if (start < used)
            extent.y += style.line_spacing;
    }
    free(run);
    return extent;
}

NcVec2 nc_measure_rich_text(const NcTextSpan *spans, int count, NcTextStyle style)
{
    return nc__layout(spans, count, style, (NcVec2){0}, false);
}

NcVec2 nc_draw_rich_text(const NcTextSpan *spans, int count, NcTextStyle style, NcVec2 origin)
{
    return nc__layout(spans, count, style, origin, true);
}

#ifdef NC_PANGO
#include <pango/pangocairo.h>
#endif

bool nc_text_shaping_available(void)
{
#ifdef NC_PANGO
    return true;
#else
    return false;
#endif
}

NcTexture nc_shape_text(const NcTextSpan *spans, int count, const char *families, float width, NcTextAlign align)
{
    NcTexture result = {0};
#ifdef NC_PANGO
    if (!nc.ready || !spans || count < 1 || !isfinite(width) || width > 16384)
        return result;
    PangoContext *context = pango_font_map_create_context(pango_cairo_font_map_get_default());
    PangoLayout *layout = pango_layout_new(context);
    PangoAttrList *list = pango_attr_list_new();
    GString *text = g_string_new(NULL);
    for (int i = 0; i < count; i++)
    {
        const NcTextSpan *s = spans + i;
        if (!nc_utf8_valid(s->text) || !(s->size > 0 && s->size <= 4096) ||
            strlen(s->text) > INT_MAX - text->len)
            goto done;
        guint start = (guint)text->len;
        g_string_append(text, s->text);
        PangoAttribute *attrs[] = {
            pango_attr_family_new(families ? families : "Sans"),
            pango_attr_size_new_absolute((int)(s->size * PANGO_SCALE)),
            pango_attr_foreground_new(s->color.r * 257, s->color.g * 257, s->color.b * 257),
            pango_attr_foreground_alpha_new(s->color.a * 257)
        };
        for (int j = 0; j < 4; j++)
        {
            attrs[j]->start_index = start;
            attrs[j]->end_index = (guint)text->len;
            pango_attr_list_insert(list, attrs[j]);
        }
    }
    pango_layout_set_text(layout, text->str, (int)text->len);
    pango_layout_set_attributes(layout, list);
    pango_layout_set_wrap(layout, PANGO_WRAP_WORD_CHAR);
    pango_layout_set_width(layout, width > 0 ? (int)(width * PANGO_SCALE) : -1);
    pango_layout_set_alignment(layout, align == NC_TEXT_CENTER ? PANGO_ALIGN_CENTER :
                                      align == NC_TEXT_RIGHT ? PANGO_ALIGN_RIGHT : PANGO_ALIGN_LEFT);
    int w, h;
    pango_layout_get_pixel_size(layout, &w, &h);
    if (width > w)
        w = (int)ceilf(width);
    if (w < 1 || h < 1 || w > 16384 || h > 16384 || w * h > 16777216)
        goto done;
    cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, w, h);
    cairo_t *cr = cairo_create(surface);
    pango_cairo_show_layout(cr, layout);
    cairo_surface_flush(surface);
    unsigned char *data = cairo_image_surface_get_data(surface);
    if (data && cairo_status(cr) == CAIRO_STATUS_SUCCESS)
    {
        NcImage img = nc_gen_image_color(w, h, (NcColor){0});
        if (img.pixels)
        {
            for (int y = 0; y < h; y++)
            {
                const uint32_t *row = (const uint32_t *)(data + y * cairo_image_surface_get_stride(surface));
                for (int x = 0; x < w; x++)
                {
                    uint32_t p = row[x];
                    int a = (int)(p >> 24);
                    if (a)
                        img.pixels[y*w+x] = NC_COLOR((int)((p>>16)&255)*255/a, (int)((p>>8)&255)*255/a, (int)(p&255)*255/a, a);
                }
            }
            result = nc_load_texture_from_image(img);
            nc_unload_image(img);
        }
    }
    cairo_destroy(cr);
    cairo_surface_destroy(surface);
done:
    g_string_free(text, TRUE);
    pango_attr_list_unref(list);
    g_object_unref(layout);
    g_object_unref(context);
#else
    (void)spans; (void)count; (void)families; (void)width; (void)align;
#endif
    return result;
}
