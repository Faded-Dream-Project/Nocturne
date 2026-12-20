// Finite orthogonal Tiled maps. Normalize XML to the same fields as TMJ.
#include "nc_internal.h"
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <limits.h>
#include <stdint.h>
#include <ctype.h>
#include "../third_party/map_parsers.h"

typedef struct NcTileInfo {
    NcRect *boxes;
    int box_count;
    bool solid;
    int *frames, *ends, length, duration;
} NcTileInfo;

typedef struct NcTileSet {
    unsigned first;
    int count, columns, spacing, margin;
    NcTexture image;
    NcTileInfo *tiles;
} NcTileSet;

typedef struct NcMapLayer {
    NcTileLayer info;
    unsigned *cells;
    int w, h;
    char name[128];
} NcMapLayer;

struct NcTileMap {
    int tw, th, layers, sets;
    NcTileSet *set;
    NcMapLayer *layer;
    double ms;
};

static cJSON *tm_get(cJSON *obj, const char *key)
{
    return cJSON_GetObjectItemCaseSensitive(obj, key);
}
static const char *tm_str(cJSON *obj, const char *key)
{
    const char *s = cJSON_GetStringValue(tm_get(obj,key));
    return s ? s : "";
}
static double tm_num(cJSON *obj, const char *key, double fallback)
{
    cJSON *v = tm_get(obj,key);
    double n = fallback;
    if (cJSON_IsNumber(v))
        n = v->valuedouble;
    else if (cJSON_IsBool(v))
        n = cJSON_IsTrue(v);
    else if (cJSON_IsString(v))
        n = !strcmp(v->valuestring,"true") ? 1 : strtod(v->valuestring,NULL);
    return isfinite(n) && fabs(n) <= 16777216 ? n : fallback;
}

static cJSON *tm_xml_child(cJSON *parent, const char *tag)
{
    const char *key = !strcmp(tag,"layer") ? "layers" : !strcmp(tag,"tileset") ? "tilesets" :
                      !strcmp(tag,"tile") ? "tiles" : !strcmp(tag,"frame") ? "animation" :
                      !strcmp(tag,"object") ? "objects" : !strcmp(tag,"property") ? "properties" : NULL;
    if (!key)
        return cJSON_AddObjectToObject(parent,tag);
    cJSON *array = tm_get(parent,key);
    if (!array)
        array = cJSON_AddArrayToObject(parent,key);
    cJSON *obj = cJSON_CreateObject();
    if (!array || !cJSON_IsArray(array) || !cJSON_AddItemToArray(array,obj))
    {
        cJSON_Delete(obj);
        return NULL;
    }
    return obj;
}

static cJSON *tm_xml(const unsigned char *data, int bytes)
{
    yxml_t parser;
    char stack[8192], attr[2048], key[128];
    yxml_init(&parser,stack,sizeof stack);
    cJSON *root = NULL, *nodes[64] = {0};
    int depth = 0, len = 0, used = 0, csv_depth = -1;
    char *csv = malloc((size_t)bytes + 1);
    if (!csv)
        return NULL;
    for (int i = 0; i < bytes; i++)
    {
        int event = yxml_parse(&parser,data[i]);
        if (event < 0)
            goto fail;
        if (event == YXML_ELEMSTART)
        {
            if (depth >= 63)
                goto fail;
            const char *tag = parser.elem;
            cJSON *parent = nodes[depth];
            cJSON *node;
            if (!depth)
                node = root = cJSON_CreateObject();
            else if (!strcmp(tag,"animation") || !strcmp(tag,"properties"))
                node = parent;
            else
                node = tm_xml_child(parent,tag);
            if (!node)
                goto fail;
            nodes[++depth] = node;
            if (!strcmp(tag,"data"))
            {
                csv_depth = depth;
                used = 0;
            }
        }
        else if (event == YXML_ATTRSTART)
        {
            if (strlen(parser.attr) >= sizeof key)
                goto fail;
            strcpy(key,parser.attr);
            len = 0;
        }
        else if (event == YXML_ATTRVAL)
        {
            size_t n = strlen(parser.data);
            if (len + n >= sizeof attr)
                goto fail;
            memcpy(attr+len,parser.data,n);
            len += (int)n;
        }
        else if (event == YXML_ATTREND)
        {
            attr[len] = 0;
            if (!cJSON_AddStringToObject(nodes[depth],key,attr))
                goto fail;
        }
        else if (event == YXML_CONTENT && depth == csv_depth)
        {
            size_t n = strlen(parser.data);
            if (used + n > (size_t)bytes)
                goto fail;
            memcpy(csv+used,parser.data,n);
            used += (int)n;
        }
        else if (event == YXML_ELEMEND)
        {
            if (depth < 1)
                goto fail;
            if (depth == csv_depth)
            {
                csv_depth = -1;
                csv[used] = 0;
                if (!cJSON_AddStringToObject(nodes[depth],"csv",csv))
                    goto fail;
            }
            depth--;
        }
    }
    if (depth || yxml_eof(&parser) < 0)
        goto fail;
    free(csv);
    return root;
fail:
    free(csv);
    cJSON_Delete(root);
    return NULL;
}

static cJSON *tm_file(const char *path)
{
    int len = 0;
    unsigned char *data = nc__read_file(path,&len);
    if (!data)
        return NULL;
    int i = len >= 3 && !memcmp(data,"\xef\xbb\xbf",3) ? 3 : 0;
    while (i < len && isspace(data[i]))
        i++;
    cJSON *root = i < len && data[i] == '<' ? tm_xml(data+i,len-i) :
                  cJSON_ParseWithLength((char *)data+i,len-i);
    free(data);
    return root;
}

static bool tm_path(char out[2048], const char *file, const char *name)
{
    if (!name || !*name || strlen(file) >= 2048)
        return false;
    size_t base = 0;
    for (size_t i = 0; file[i]; i++)
        if (file[i] == '/' || file[i] == '\\')
            base = i+1;
    if (name[0] == '/' || name[1] == ':')
        base = 0;
    if (base + strlen(name) >= 2048)
        return false;
    memcpy(out,file,base);
    strcpy(out+base,name);
    return true;
}

static bool tm_tile(NcTileSet *set, cJSON *tile)
{
    int id = (int)tm_num(tile,"id",-1);
    if (id < 0 || id >= set->count)
        return false;
    NcTileInfo *info = set->tiles + id;
    cJSON *v;
    cJSON_ArrayForEach(v,tm_get(tile,"properties"))
        if (!strcmp(tm_str(v,"name"),"solid"))
            info->solid = tm_num(v,"value",0) != 0;
    cJSON *boxes = tm_get(tm_get(tile,"objectgroup"),"objects");
    int n = cJSON_GetArraySize(boxes);
    if (n)
    {
        if (info->boxes || !(info->boxes = calloc(n,sizeof(NcRect))))
            return false;
        cJSON_ArrayForEach(v,boxes)
        {
            NcRect box = {tm_num(v,"x",0),tm_num(v,"y",0),tm_num(v,"width",0),tm_num(v,"height",0)};
            if (box.width > 0 && box.height > 0)
                info->boxes[info->box_count++] = box;
        }
    }
    cJSON *frames = tm_get(tile,"animation");
    n = cJSON_GetArraySize(frames);
    if (n)
    {
        if (info->frames || !(info->frames = calloc((size_t)n,2*sizeof(int))))
            return false;
        info->ends = info->frames + n;
        cJSON_ArrayForEach(v,frames)
        {
            int frame = (int)tm_num(v,"tileid",-1), duration = (int)tm_num(v,"duration",0);
            if (frame < 0 || frame >= set->count || duration < 1 || duration > INT_MAX-info->duration)
                return false;
            info->duration += duration;
            info->frames[info->length] = frame;
            info->ends[info->length++] = info->duration;
        }
    }
    return true;
}

static bool tm_set(NcTileMap *map, NcTileSet *set, cJSON *obj, const char *path)
{
    char file[2048];
    const char *image = tm_str(obj,"image");
    if (!*image)
        image = tm_str(tm_get(obj,"image"),"source");
    if (!tm_path(file,path,image) || tm_num(obj,"tilewidth",0) != map->tw ||
        tm_num(obj,"tileheight",0) != map->th)
        return false;
    set->image = nc_load_texture(file);
    if (!set->image.id)
        return false;
    set->margin = (int)tm_num(obj,"margin",0);
    set->spacing = (int)tm_num(obj,"spacing",0);
    if (set->margin < 0 || set->spacing < 0)
        return false;
    int cols = (set->image.width-2*set->margin+set->spacing)/(map->tw+set->spacing);
    int rows = (set->image.height-2*set->margin+set->spacing)/(map->th+set->spacing);
    if (cols < 1 || rows < 1 || cols > 1048576 / rows)
        return false;
    set->columns = (int)tm_num(obj,"columns",cols);
    set->count = (int)tm_num(obj,"tilecount",cols*rows);
    if (set->columns < 1 || set->columns > cols || set->count < 1 || set->count > set->columns*rows)
        return false;
    set->tiles = calloc(set->count,sizeof(NcTileInfo));
    if (!set->tiles)
        return false;
    cJSON *tile;
    cJSON_ArrayForEach(tile,tm_get(obj,"tiles"))
        if (!tm_tile(set,tile))
            return false;
    return true;
}

static bool tm_cells(NcMapLayer *l, cJSON *data)
{
    int n = l->w * l->h;
    l->cells = calloc((size_t)n,sizeof(unsigned));
    if (!l->cells)
        return false;
    if (cJSON_IsArray(data))
    {
        int i = 0;
        cJSON *v;
        cJSON_ArrayForEach(v,data)
        {
            double gid = cJSON_GetNumberValue(v);
            if (i >= n || !(gid >= 0 && gid <= UINT32_MAX) || floor(gid) != gid)
                return false;
            l->cells[i++] = (unsigned)gid;
        }
        return i == n;
    }
    if (strcmp(tm_str(data,"encoding"),"csv"))
        return false;
    const char *p = tm_str(data,"csv");
    for (int i = 0; i < n; i++)
    {
        while (isspace((unsigned char)*p))
            p++;
        if (!isdigit((unsigned char)*p))
            return false;
        char *end;
        unsigned long long gid = strtoull(p,&end,10);
        if (gid > UINT32_MAX)
            return false;
        l->cells[i] = (unsigned)gid;
        p = end;
        while (isspace((unsigned char)*p))
            p++;
        if (i+1 < n && *p != ',')
            return false;
        if (*p == ',')
            p++;
    }
    return !p[strspn(p," \r\n\t")];
}

void nc_unload_tilemap(NcTileMap *map)
{
    if (!map)
        return;
    for (int i = 0; i < map->layers; i++)
        free(map->layer[i].cells);
    for (int i = 0; i < map->sets; i++)
    {
        NcTileSet *s = &map->set[i];
        if (s->tiles)
            for (int j = 0; j < s->count; j++)
            {
                free(s->tiles[j].boxes);
                free(s->tiles[j].frames);
            }
        free(s->tiles);
        nc_unload_texture(s->image);
    }
    free(map->layer);
    free(map->set);
    free(map);
}

NcTileMap *nc_load_tilemap(const char *path)
{
    if (!path || !nc.ready)
        return NULL;
    cJSON *root = tm_file(path);
    NcTileMap *map = calloc(1,sizeof(*map));
    cJSON *sets = tm_get(root,"tilesets"), *layers = tm_get(root,"layers");
    if (!map || !root || strcmp(tm_str(root,"orientation"),"orthogonal") ||
        tm_num(root,"infinite",0) || !cJSON_IsArray(sets) || !cJSON_IsArray(layers))
        goto fail;
    map->tw = (int)tm_num(root,"tilewidth",0);
    map->th = (int)tm_num(root,"tileheight",0);
    if (map->tw < 1 || map->th < 1 || map->tw > 16384 || map->th > 16384)
        goto fail;
    map->set = calloc(cJSON_GetArraySize(sets),sizeof(NcTileSet));
    map->layer = calloc(cJSON_GetArraySize(layers),sizeof(NcMapLayer));
    if (!map->set || !map->layer)
        goto fail;
    cJSON *item;
    cJSON_ArrayForEach(item,sets)
    {
        NcTileSet *set = &map->set[map->sets++];
        int first = (int)tm_num(item,"firstgid",0);
        if (first < 1)
            goto fail;
        set->first = (unsigned)first;
        const char *external = tm_str(item,"source");
        if (*external)
        {
            char file[2048];
            if (!tm_path(file,path,external))
                goto fail;
            cJSON *ts = tm_file(file);
            bool ok = ts && tm_set(map,set,ts,file);
            cJSON_Delete(ts);
            if (!ok)
                goto fail;
        }
        else if (!tm_set(map,set,item,path))
            goto fail;
    }
    cJSON_ArrayForEach(item,layers)
    {
        if (*tm_str(item,"type") && strcmp(tm_str(item,"type"),"tilelayer"))
            continue;
        NcMapLayer *l = &map->layer[map->layers++];
        l->w = (int)tm_num(item,"width",0);
        l->h = (int)tm_num(item,"height",0);
        if (l->w <= 0 || l->h <= 0 || l->w > 16777216/l->h || !tm_cells(l,tm_get(item,"data")))
            goto fail;
        snprintf(l->name,sizeof l->name,"%s",tm_str(item,"name"));
        l->info = (NcTileLayer){l->name,l->w,l->h,
            {tm_num(item,"offsetx",0)+map->tw*tm_num(item,"x",0),
             tm_num(item,"offsety",0)+map->th*tm_num(item,"y",0)},
            tm_num(item,"opacity",1),tm_num(item,"visible",1) != 0};
    }
    if (!map->layers || !map->sets)
        goto fail;
    cJSON_Delete(root);
    return map;
fail:
    cJSON_Delete(root);
    nc_unload_tilemap(map);
    return NULL;
}

int nc_tilemap_layer_count(const NcTileMap *map)
{
    return map ? map->layers : 0;
}
NcTileLayer *nc_tilemap_layer(NcTileMap *map, int layer)
{
    return map && layer >= 0 && layer < map->layers ? &map->layer[layer].info : NULL;
}
unsigned nc_tile_gid(const NcTileMap *map, int layer, int x, int y)
{
    if (!map || layer < 0 || layer >= map->layers)
        return 0;
    const NcMapLayer *l = map->layer + layer;
    return x >= 0 && x < l->w && y >= 0 && y < l->h ? l->cells[y*l->w+x] & 0x0fffffffu : 0;
}
void nc_update_tilemap(NcTileMap *map, float seconds)
{
    if (map && isfinite(seconds) && seconds > 0)
        map->ms += seconds * 1000.0;
}

static int tm_limit(float v, int bound)
{
    return (int)fminf(fmaxf(v,0), (float)bound);
}

static NcVec2 tm_uv(float u, float v, unsigned bits)
{
    if (bits & 0x80000000u)
        u = 1-u;
    if (bits & 0x40000000u)
        v = 1-v;
    return bits & 0x20000000u ? (NcVec2){v,u} : (NcVec2){u,v};
}

static int tm_visit(const NcTileMap *map, const NcMapLayer *layer, const NcRect *view, bool collide)
{
    const NcTileLayer *l = &layer->info;
    int x0 = 0, y0 = 0, x1 = layer->w, y1 = layer->h;
    float w = (float)map->tw, h = (float)map->th;
    if (view)
    {
        if (!(view->width > 0 && view->height > 0))
            return 0;
        x0 = tm_limit(floorf((view->x-l->offset.x)/w),x1);
        y0 = tm_limit(floorf((view->y-l->offset.y)/h),y1);
        x1 = tm_limit(ceilf((view->x+view->width-l->offset.x)/w),x1);
        y1 = tm_limit(ceilf((view->y+view->height-l->offset.y)/h),y1);
    }
    int drawn = 0;
    for (int y = y0; y < y1; y++)
        for (int x = x0; x < x1; x++)
        {
            unsigned bits = layer->cells[y*layer->w+x], gid = bits & 0x0fffffffu;
            if (!gid)
                continue;
            const NcTileSet *set = NULL;
            for (int k = 0; k < map->sets; k++)
                if (gid >= map->set[k].first && gid-map->set[k].first < (unsigned)map->set[k].count)
                    set = map->set+k;
            if (!set)
                continue;
            int id = (int)(gid-set->first);
            const NcTileInfo *tile = set->tiles+id;
            float dx = l->offset.x+x*w, dy = l->offset.y+y*h;
            if (collide)
            {
                if (tile->solid)
                    return 1;
                NcVec2 a = tm_uv((view->x-dx)/w,(view->y-dy)/h,bits);
                NcVec2 b = tm_uv((view->x+view->width-dx)/w,(view->y+view->height-dy)/h,bits);
                for (int j = 0; j < tile->box_count; j++)
                {
                    NcRect r = tile->boxes[j];
                    if (fminf(a.x,b.x)*w < r.x+r.width && fmaxf(a.x,b.x)*w > r.x &&
                        fminf(a.y,b.y)*h < r.y+r.height && fmaxf(a.y,b.y)*h > r.y)
                        return 1;
                }
                continue;
            }
            if (tile->duration)
            {
                double time = fmod(map->ms,tile->duration);
                for (int j = 0; j < tile->length; j++)
                    if (time < tile->ends[j])
                    {
                        id = tile->frames[j];
                        break;
                    }
            }
            float sx = set->margin+(id%set->columns)*(w+set->spacing);
            float sy = set->margin+(id/set->columns)*(h+set->spacing);
            NcVertex2D quad[4];
            NcColor tint = NC_COLOR(255,255,255,255*fminf(1,fmaxf(0,l->opacity)));
            for (int j = 0; j < 4; j++)
            {
                float u = j == 1 || j == 2, v = j >= 2;
                NcVec2 uv = tm_uv(u,v,bits);
                quad[j] = nc__vert(dx+u*w,dy+v*h,tint,(sx+uv.x*w)/set->image.width,
                                   (sy+uv.y*h)/set->image.height);
            }
            nc__batch_quad(set->image.id,quad);
            drawn++;
        }
    return drawn;
}
int nc_draw_tilemap(const NcTileMap *map, const NcRect *view)
{
    int n = 0;
    if (!map || !nc.ready)
        return 0;
    NcRect viewport;
    if (!view)
    {
        int w,h;
        if (!nc__target_size(&w,&h))
        {
            w = nc.window_width;
            h = nc.window_height;
        }
        NcVec2 lo = nc_screen_to_world2d(nc.active_view,(NcVec2){0}), hi = lo;
        for (int j = 1; j <= 3; j++)
        {
            NcVec2 p = nc_screen_to_world2d(nc.active_view,(NcVec2){j & 1 ? w : 0,j & 2 ? h : 0});
            lo.x = fminf(lo.x,p.x);
            lo.y = fminf(lo.y,p.y);
            hi.x = fmaxf(hi.x,p.x);
            hi.y = fmaxf(hi.y,p.y);
        }
        viewport = (NcRect){lo.x,lo.y,hi.x-lo.x,hi.y-lo.y};
        view = &viewport;
    }
    for (int i = 0; i < map->layers; i++)
            if (map->layer[i].info.visible && map->layer[i].info.opacity > 0)
                n += tm_visit(map,map->layer+i,view,false);
    return n;
}
bool nc_tilemap_collides(const NcTileMap *map, int layer, NcRect box)
{
    return map && layer >= 0 && layer < map->layers && tm_visit(map,map->layer+layer,&box,true);
}
