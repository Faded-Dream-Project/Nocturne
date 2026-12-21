/*
    A* with an indexed binary heap. One entry per node bounds memory even
    when a cheaper path reopens an already expanded node.
*/
#include "nc_internal.h"
#include <limits.h>
#include <math.h>
#include <stdlib.h>

typedef struct NcSearchNode {
    float cost, priority;
    int parent, slot;
} NcSearchNode;

static void nc__heap_place(NcSearchNode *nodes, int *heap, int slot, int id)
{
    heap[slot] = id;
    nodes[id].slot = slot;
}

static int nc__heap_pop(NcSearchNode *nodes, int *heap, int *size)
{
    int first = heap[0], last = heap[--*size], i = 0;
    while (i < *size/2)
    {
        int child = 2*i+1;
        if (child+1 < *size && nodes[heap[child+1]].priority < nodes[heap[child]].priority)
            ++child;
        if (nodes[last].priority <= nodes[heap[child]].priority)
            break;
        nc__heap_place(nodes,heap,i,heap[child]);
        i = child;
    }
    if (*size)
        nc__heap_place(nodes,heap,i,last);
    nodes[first].slot = -1;
    return first;
}

int nc_astar(int count, int start, int goal, NcNeighbor neighbor, NcHeuristic heuristic,
             void *user, int *path, int capacity)
{
    if (count <= 0 || (unsigned)start >= (unsigned)count || (unsigned)goal >= (unsigned)count ||
        !neighbor || capacity < 0 || (!path && capacity))
        return 0;
    NcSearchNode *nodes = calloc((size_t)count,sizeof *nodes);
    int *heap = calloc((size_t)count,sizeof *heap);
    int size = 1, length = 0;
    if (!nodes || !heap)
        goto done;
    for (int i = 0; i < count; ++i)
        nodes[i] = (NcSearchNode){INFINITY,0,-1,-1};
    nodes[start].cost = 0;
    nc__heap_place(nodes,heap,0,start);
    while (size)
    {
        int current = nc__heap_pop(nodes,heap,&size);
        if (current == goal)
        {
            for (int i = goal; i >= 0; i = nodes[i].parent)
                ++length;
            if (capacity >= length)
            {
                int pos = length;
                for (int i = goal; i >= 0; i = nodes[i].parent)
                    path[--pos] = i;
            }
            break;
        }
        for (int ordinal = 0; ordinal < INT_MAX; ++ordinal)
        {
            float cost = -1;
            int id = neighbor(current,ordinal,&cost,user);
            if (id == -1)
                break;
            if (ordinal >= count || (unsigned)id >= (unsigned)count || cost < 0 || !isfinite(cost))
                goto done;
            float next = nodes[current].cost + cost;
            if (next >= nodes[id].cost)
                continue;
            float h = heuristic ? heuristic(id,goal,user) : 0;
            if (h < 0 || !isfinite(next+h))
                goto done;
            nodes[id].cost = next;
            nodes[id].priority = next+h;
            nodes[id].parent = current;
            int slot = nodes[id].slot < 0 ? size++ : nodes[id].slot;
            while (slot > 0)
            {
                int parent = (slot-1)/2;
                if (nodes[heap[parent]].priority <= next+h)
                    break;
                nc__heap_place(nodes,heap,slot,heap[parent]);
                slot = parent;
            }
            nc__heap_place(nodes,heap,slot,id);
        }
    }
done:
    free(heap);
    free(nodes);
    return length;
}

typedef struct NcPathGrid {
    const unsigned char *blocked;
    int width, height;
    bool diagonal;
} NcPathGrid;

static int nc__grid_neighbor(int node, int ordinal, float *cost, void *user)
{
    static const int dx[] = {1,0,-1,0,1,-1,-1,1};
    static const int dy[] = {0,1,0,-1,1,1,-1,-1};
    NcPathGrid *grid = user;
    int w = grid->width, x = node%w, y = node/w;
    for (int i = 0; i < (grid->diagonal ? 8 : 4); ++i)
    {
        int u = x+dx[i], v = y+dy[i];
        if (u < 0 || u >= w || v < 0 || v >= grid->height || grid->blocked[v*w+u])
            continue;
        if (i >= 4 && (grid->blocked[y*w+u] || grid->blocked[v*w+x]))
            continue;
        if (ordinal-- == 0)
        {
            *cost = i >= 4 ? 1.41421356f : 1;
            return v*w+u;
        }
    }
    return -1;
}

static float nc__grid_heuristic(int node, int goal, void *user)
{
    NcPathGrid *grid = user;
    int w = grid->width;
    float dx = (float)abs(node%w-goal%w), dy = (float)abs(node/w-goal/w);
    return grid->diagonal ? fmaxf(dx,dy)+0.41421356f*fminf(dx,dy) : dx+dy;
}

int nc_grid_path(const unsigned char *blocked, int width, int height, int start, int goal,
                 bool diagonal, int *path, int capacity)
{
    if (!blocked || width <= 0 || height <= 0 || width > INT_MAX/height)
        return 0;
    int count = width*height;
    if ((unsigned)start >= (unsigned)count || (unsigned)goal >= (unsigned)count ||
        blocked[start] || blocked[goal])
        return 0;
    NcPathGrid grid = {blocked,width,height,diagonal};
    return nc_astar(count,start,goal,nc__grid_neighbor,nc__grid_heuristic,&grid,path,capacity);
}

typedef struct NcNavGraph {
    const NcNavTriangle *mesh;
    NcVec3 *centers;
} NcNavGraph;

static float nc__nav_distance(int node, int goal, void *user)
{
    NcNavGraph *graph = user;
    return nc_vec3_length(nc_vec3_sub(graph->centers[node],graph->centers[goal]));
}

static int nc__nav_neighbor(int node, int ordinal, float *cost, void *user)
{
    NcNavGraph *graph = user;
    for (int i = 0; i < 3; ++i)
    {
        int next = graph->mesh[node].neighbors[i];
        if (next >= 0 && ordinal-- == 0)
        {
            *cost = nc__nav_distance(node,next,user);
            return next;
        }
    }
    return -1;
}

int nc_navmesh_path(const NcNavTriangle *mesh, int count, int start, int goal,
                    int *path, int capacity)
{
    if (!mesh || count <= 0)
        return 0;
    NcNavGraph graph = {mesh,calloc((size_t)count,sizeof(NcVec3))};
    if (!graph.centers)
        return 0;
    int length = 0;
    for (int i = 0; i < count; ++i)
    {
        const NcVec3 *p = mesh[i].vertices;
        NcVec3 n = nc_vec3_cross(nc_vec3_sub(p[1],p[0]),nc_vec3_sub(p[2],p[0]));
        if (!(nc_vec3_dot(n,n) > 0) || !isfinite(nc_vec3_dot(n,n)))
            goto done;
        for (int j = 0; j < 3; ++j)
        {
            int id = mesh[i].neighbors[j];
            if (id < -1 || id >= count)
                goto done;
            graph.centers[i] = nc_vec3_add(graph.centers[i],nc_vec3_scale(p[j],1.0f/3));
        }
    }
    length = nc_astar(count,start,goal,nc__nav_neighbor,nc__nav_distance,&graph,path,capacity);
done:
    free(graph.centers);
    return length;
}
