// CPU geometry, spatial index equivalence and navigation. No window required.
#include "nocturne.h"
#include <math.h>
#include <stdio.h>
#include <string.h>

static int failures;
static void check(bool result, const char *label)
{
    printf("%s %s\n", result ? "ok" : "FAIL", label);
    failures += !result;
}

static void shapes(void)
{
    NcRect r = {-1,-1,2,2};
    NcVec2 a = {0,0}, b = {2,0}, c = {0,2};
    check(nc_point_in_rect(a,r) && nc_rects_overlap(r,(NcRect){1,1,1,1}) &&
          !nc_rects_overlap(r,(NcRect){1,0,-1,1}), "rectangle boundaries and invalid extents");
    check(nc_point_in_circle(b,a,2) && nc_circles_overlap(a,1,b,1) &&
          !nc_circle_vs_rect(nc_vec2(2,2),1,r) && !nc_point_in_circle(a,a,-1),
          "circle tangency, separated corner and invalid radius");
    check(nc_point_in_triangle(nc_vec2(1,1),c,b,a) && !nc_point_in_triangle(a,a,b,b) &&
          nc_circle_vs_triangle(nc_vec2(1,-1),1,a,b,c) && nc_point_in_capsule2d(c,a,b,2),
          "triangle winding, degenerate face, edge and capsule");
    NcVec3 o = {0}, x = {2,0,0}, y = {0,2,0}, z = {0,0,2};
    NcBounds3 box = {{-1,-1,-1},{1,1,1}};
    check(nc_point_in_box(o,box) && nc_sphere_vs_box(x,1,box) &&
          !nc_sphere_vs_box(x,0.9f,box) && nc_sphere_vs_capsule(x,1,o,o,1),
          "sphere against box and zero-length capsule");
    check(nc_capsules_overlap(nc_vec3(-2,0,0),x,0,nc_vec3(0,-2,0),y,0) &&
          !nc_capsules_overlap(o,x,0.25f,y,nc_vec3(2,2,0),0.25f),
          "crossing and parallel capsules");
    check(nc_sphere_vs_triangle(nc_vec3(0.5f,0.5f,1),1,o,x,y) &&
          !nc_sphere_vs_triangle(z,1,o,x,y), "triangle interior distance");
    NcRayHit hit = nc_ray_vs_circle(a,b,nc_vec2(5,0),1,4);
    check(hit.hit && hit.distance == 4 && hit.normal.x == -1 &&
          !nc_ray_vs_circle(a,b,nc_vec2(5,0),1,3).hit &&
          !nc_ray_vs_sphere(o,o,x,2,5).hit, "normalized rays, distance limit and zero direction");
    hit = nc_ray_vs_rect(nc_vec2(-3,0),b,r,5);
    check(hit.hit && hit.distance == 2 && hit.normal.x == -1, "2D slab hit");
    hit = nc_ray_vs_aabb(o,x,box,10);
    check(hit.hit && hit.distance == 0 && hit.normal.x == -1 &&
          !nc_ray_vs_aabb(o,x,(NcBounds3){box.max,box.min},10).hit,
          "inside slab normal and reversed bounds");
    hit = nc_sweep_rect(r,nc_vec2(20,0),(NcRect){5,-1,1,2});
    check(hit.hit && hit.distance == 4 && hit.point.x == 4 && hit.normal.x == -1 &&
          !nc_sweep_rect(r,nc_vec2(3,0),(NcRect){5,-1,1,2}).hit, "sweep through thin wall");
    hit = nc_sweep_sphere(o,1,nc_vec3(0,0,20),nc_vec3(0,0,8),2);
    check(hit.hit && hit.distance == 5 && hit.normal.z == -1 &&
          nc_sweep_circle(a,2,a,b,1).hit && nc_sweep_box(box,o,box).hit,
          "sphere sweep and stationary overlap");
}

static void picking(void)
{
    NcCamera3D cam = {{0,0,5},{0,0,0},{0,1,0},90,NC_CAMERA_PERSPECTIVE};
    NcVec3 o, d;
    check(nc_pick_ray(cam,nc_vec2(400,200),800,400,&o,&d) && o.z == 5 && d.z == -1,
          "center pick points forward");
    NcVertex3D v[] = {{.x=-1,.y=-1},{.x=1,.y=-1},{.y=1},
                      {.x=-1,.y=-1,.z=1},{.x=1,.y=-1,.z=1},{.y=1,.z=1}};
    unsigned indices[] = {0,1,2,5,4,3};
    int tri = -1;
    NcRayHit hit = nc_ray_vs_mesh(o,d,10,v,6,indices,6,nc_mat4_scale(1,1,2),&tri);
    check(hit.hit && tri == 1 && hit.distance == 3 && hit.normal.z == 1,
          "nearest transformed triangle with reversed winding");
    indices[5] = 6;
    check(!nc_ray_vs_mesh(o,d,10,v,6,indices,6,nc_mat4_identity(),&tri).hit && tri == -1,
          "invalid index rejects whole mesh");
    cam.projection = NC_CAMERA_ORTHOGRAPHIC;
    check(nc_pick_ray(cam,nc_vec2(800,0),800,400,&o,&d) && o.x == 10 && o.y == 5 && d.z == -1 &&
          !nc_pick_ray(cam,nc_vec2(0,0),0,1,&o,&d), "orthographic offset and empty viewport");
}

static bool compare_index(NcSpatialKind kind)
{
    enum { N = 137 };
    NcBounds3 boxes[N];
    for (int i = 0; i < N; ++i)
    {
        NcVec3 p = {(float)(i*11%31-15),(float)(i*7%23-11),(float)(i%7-3)};
        boxes[i] = (NcBounds3){p,nc_vec3_add(p,nc_vec3((float)(i%5),2,1))};
    }
    NcSpatialIndex *s = nc_build_spatial_index(kind,boxes,N,2.5f);
    if (!s)
        return false;
    bool ok = true;
    for (int i = -20; i < 20 && ok; ++i)
    {
        NcBounds3 region = {{i,-4,-1},{i+4,4,1}};
        NcVec3 o = {i,-20,0}, d = {0,1,0};
        for (int ray = 0; ray < 2; ++ray)
        {
            int ids[N];
            bool seen[N] = {false};
            int n = ray ? nc_query_spatial_ray(s,o,d,40,ids,N) : nc_query_spatial(s,region,ids,N);
            ok &= n >= 0 && n <= N;
            for (int j = 0; j < n && ok; ++j)
            {
                ok &= (unsigned)ids[j] < N && !seen[ids[j]];
                if (ok)
                    seen[ids[j]] = true;
            }
            for (int j = 0; j < N; ++j)
                ok &= seen[j] == (ray ? nc_ray_vs_aabb(o,d,boxes[j],40).hit :
                                        nc_boxes_overlap(region,boxes[j]));
            if (!ray)
                ok &= nc_query_spatial(s,region,NULL,0) == n && nc_query_spatial(s,region,ids,1) == n;
        }
    }
    nc_free_spatial_index(s);
    return ok;
}

static int neighbor(int node, int ordinal, float *cost, void *user)
{
    (void)user;
    if (node == 0 && ordinal < 2)
    {
        *cost = ordinal ? 1 : 8;
        return ordinal ? 2 : 1;
    }
    if (!ordinal && (node == 1 || node == 2))
    {
        *cost = 1;
        return node == 1 ? 3 : 1;
    }
    return -1;
}

static void navigation(void)
{
    int path[16] = {-1};
    unsigned char grid[9] = {0,1,0, 0,1,0, 0,0,0};
    check(nc_grid_path(grid,3,3,0,2,true,path,2) == 7 && path[0] == -1 &&
          nc_grid_path(grid,3,3,0,2,false,path,16) == 7 && path[3] == 7 && path[6] == 2,
          "no corner cutting and short buffer remains intact");
    grid[7] = 1;
    check(!nc_grid_path(grid,3,3,0,2,true,path,16) &&
          nc_grid_path(grid,3,3,2,2,true,NULL,0) == 1, "unreachable and trivial paths");
    memset(grid,0,sizeof grid);
    check(nc_grid_path(grid,3,3,0,8,true,path,16) == 3 && path[1] == 4, "diagonal path");
    check(nc_astar(4,0,3,neighbor,NULL,NULL,path,16) == 4 && path[1] == 2 && path[2] == 1,
          "cheaper route updates priority");
    NcNavTriangle nav[] = {
        {{{0,0,0},{1,0,0},{0,1,0}}, {-1,1,-1}},
        {{{0,1,0},{1,0,0},{1,1,0}}, {0,-1,-1}}
    };
    check(nc_navmesh_path(nav,2,0,1,path,16) == 2 && path[1] == 1, "navmesh corridor");
    nav[0].neighbors[1] = 2;
    check(!nc_navmesh_path(nav,2,0,1,path,16), "invalid navmesh adjacency");
}

int main(void)
{
    shapes();
    picking();
    check(compare_index(NC_SPATIAL_GRID), "uniform grid matches exhaustive queries");
    check(compare_index(NC_SPATIAL_QUADTREE), "quadtree matches exhaustive queries");
    check(compare_index(NC_SPATIAL_BVH), "BVH matches exhaustive queries");
    check(!nc_build_spatial_index(NC_SPATIAL_GRID,NULL,0,0) &&
          !nc_query_spatial(NULL,(NcBounds3){{0,0,0},{0,0,0}},NULL,0), "invalid spatial input");
    navigation();
    return failures != 0;
}
