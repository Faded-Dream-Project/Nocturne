/*
    Static spatial indexes. Store each item once by center. Tight aggregate
    bounds keep objects crossing a partition visible from either side.
*/
#include "nc_internal.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>

typedef struct NcSpatialItem {
    NcBounds3 box;
    NcVec3 center;
    double key, row;
    int id;
} NcSpatialItem;

typedef struct NcSpatialNode {
    NcBounds3 box;
    int first, count, children[4];
} NcSpatialNode;

struct NcSpatialIndex {
    NcSpatialKind kind;
    NcSpatialItem *items;
    NcSpatialNode *nodes;
    int count, used;
    float cell;
    double reach_x, reach_y;
};

static int nc__spatial_compare(const void *left, const void *right)
{
    const NcSpatialItem *a = left, *b = right;
    if (a->key != b->key)
        return a->key < b->key ? -1 : 1;
    if (a->row != b->row)
        return a->row < b->row ? -1 : 1;
    return a->id - b->id;
}

static NcBounds3 nc__spatial_union(NcBounds3 a, NcBounds3 b)
{
    return (NcBounds3){{fminf(a.min.x,b.min.x),fminf(a.min.y,b.min.y),fminf(a.min.z,b.min.z)},
                       {fmaxf(a.max.x,b.max.x),fmaxf(a.max.y,b.max.y),fmaxf(a.max.z,b.max.z)}};
}

// Child indices start at one. Splits always have at least two children,
// so a tree of n items needs at most 2n-1 nodes.
static int nc__spatial_split(NcSpatialIndex *s, int first, int count, int depth)
{
    int id = ++s->used;
    NcSpatialNode *node = &s->nodes[id];
    NcSpatialItem *items = s->items + first;
    node->first = first;
    node->count = count;
    node->box = items[0].box;
    for (int i = 1; i < count; ++i)
        node->box = nc__spatial_union(node->box,items[i].box);
    if (count <= 4 || depth == 48)
        return id;

    bool quad = s->kind == NC_SPATIAL_QUADTREE;
    NcVec3 span = nc_vec3_sub(node->box.max,node->box.min);
    NcVec3 mid = nc_vec3_add(nc_vec3_scale(node->box.min,0.5f),nc_vec3_scale(node->box.max,0.5f));
    for (int i = 0; i < count; ++i)
    {
        NcVec3 c = items[i].center;
        if (quad)
            items[i].key = (c.x >= mid.x) + 2*(c.y >= mid.y);
        else
            items[i].key = span.z > fmaxf(span.x,span.y) ? c.z : span.y > span.x ? c.y : c.x;
    }
    qsort(items,(size_t)count,sizeof *items,nc__spatial_compare);
    if (quad && items[0].key == items[count-1].key)
        return id;
    node->count = 0;
    int start = 0;
    for (int child = 0; start < count; ++child)
    {
        int end = start == 0 ? count/2 : count;
        if (quad)
        {
            end = start+1;
            while (end < count && items[end].key == items[start].key)
                ++end;
        }
        node->children[child] = nc__spatial_split(s,first+start,end-start,depth+1);
        start = end;
    }
    return id;
}

void nc_free_spatial_index(NcSpatialIndex *s)
{
    if (s)
    {
        free(s->items);
        free(s->nodes);
        free(s);
    }
}

NcSpatialIndex *nc_build_spatial_index(NcSpatialKind kind, const NcBounds3 *boxes,
                                       int count, float cell_size)
{
    if ((unsigned)kind > NC_SPATIAL_BVH || !boxes || count <= 0 || count > INT_MAX/2 ||
        (kind == NC_SPATIAL_GRID && (!isfinite(cell_size) || cell_size <= 0)))
        return NULL;
    NcSpatialIndex *s = calloc(1,sizeof *s);
    if (!s)
        return NULL;
    s->kind = kind;
    s->count = count;
    s->cell = cell_size;
    s->items = calloc((size_t)count,sizeof *s->items);
    if (kind != NC_SPATIAL_GRID)
        s->nodes = calloc((size_t)count*2,sizeof *s->nodes);
    if (!s->items || (!s->nodes && kind != NC_SPATIAL_GRID))
        goto fail;
    for (int i = 0; i < count; ++i)
    {
        NcBounds3 b = boxes[i];
        if (!nc_boxes_overlap(b,b))
            goto fail;
        NcSpatialItem *item = &s->items[i];
        item->id = i;
        item->box = b;
        item->center = nc_vec3_add(nc_vec3_scale(b.min,0.5f),nc_vec3_scale(b.max,0.5f));
        if (kind == NC_SPATIAL_GRID)
        {
            double x = item->center.x, y = item->center.y;
            item->key = floor(x/cell_size);
            item->row = floor(y/cell_size);
            s->reach_x = fmax(s->reach_x,fmax(x-b.min.x,b.max.x-x));
            s->reach_y = fmax(s->reach_y,fmax(y-b.min.y,b.max.y-y));
        }
    }
    if (kind == NC_SPATIAL_GRID)
        qsort(s->items,(size_t)count,sizeof *s->items,nc__spatial_compare);
    else
        nc__spatial_split(s,0,count,0);
    return s;
fail:
    nc_free_spatial_index(s);
    return NULL;
}

typedef struct NcSpatialQuery {
    NcBounds3 region;
    NcVec3 origin, direction;
    bool ray;
    float limit;
    int *out, capacity, hits;
} NcSpatialQuery;

static bool nc__spatial_match(const NcSpatialQuery *q, NcBounds3 box)
{
    if (q->ray)
        return nc_ray_vs_aabb(q->origin,q->direction,box,q->limit).hit;
    return nc_boxes_overlap(q->region,box);
}

static void nc__spatial_emit(NcSpatialQuery *q, const NcSpatialItem *item)
{
    if (nc__spatial_match(q,item->box))
    {
        if (q->hits < q->capacity)
            q->out[q->hits] = item->id;
        ++q->hits;
    }
}

static void nc__spatial_visit(const NcSpatialIndex *s, int id, NcSpatialQuery *q)
{
    const NcSpatialNode *node = s->nodes + id;
    if (!nc__spatial_match(q,node->box))
        return;
    for (int i = 0; i < node->count; ++i)
        nc__spatial_emit(q,s->items+node->first+i);
    for (int i = 0; i < 4 && node->children[i]; ++i)
        nc__spatial_visit(s,node->children[i],q);
}

static int nc__spatial_run(const NcSpatialIndex *s, NcSpatialQuery q)
{
    if (!s || q.capacity < 0 || (!q.out && q.capacity))
        return 0;
    if (s->kind != NC_SPATIAL_GRID)
        nc__spatial_visit(s,1,&q);
    else
    {
        // Search the occupied columns, never iterate across empty world space.
        double left = floor((q.region.min.x-s->reach_x)/s->cell);
        double right = floor((q.region.max.x+s->reach_x)/s->cell);
        double top = floor((q.region.min.y-s->reach_y)/s->cell);
        double bottom = floor((q.region.max.y+s->reach_y)/s->cell);
        int lo = 0, hi = s->count;
        while (lo < hi)
        {
            int mid = lo + (hi-lo)/2;
            if (s->items[mid].key < left) lo = mid+1;
            else hi = mid;
        }
        for (int i = lo; i < s->count && s->items[i].key <= right; ++i)
            if (s->items[i].row >= top && s->items[i].row <= bottom)
                nc__spatial_emit(&q,s->items+i);
    }
    return q.hits;
}

int nc_query_spatial(const NcSpatialIndex *s, NcBounds3 region, int *out, int capacity)
{
    if (!nc_boxes_overlap(region,region))
        return 0;
    return nc__spatial_run(s,(NcSpatialQuery){.region=region,.out=out,.capacity=capacity});
}

int nc_query_spatial_ray(const NcSpatialIndex *s, NcVec3 origin, NcVec3 direction,
                         float limit, int *out, int capacity)
{
    direction = nc_vec3_normalize(direction);
    if (!isfinite(limit) || limit < 0 || !(nc_vec3_dot(direction,direction) > 0) ||
        !isfinite(origin.x) || !isfinite(origin.y) || !isfinite(origin.z))
        return 0;
    NcVec3 end = nc_vec3_add(origin,nc_vec3_scale(direction,limit));
    NcBounds3 region = nc__spatial_union((NcBounds3){origin,origin},(NcBounds3){end,end});
    return nc__spatial_run(s,(NcSpatialQuery){region,origin,direction,true,limit,out,capacity,0});
}
