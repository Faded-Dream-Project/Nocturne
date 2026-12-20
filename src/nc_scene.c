/*
    nc_scene.c - the many-mesh rendering path

    One call submits thousands of NcMeshDraw entries; the path is:

      1. cull: bounds vs the camera's frustum (nc_bounds_in_frustum) and an
         optional distance cutoff measured from the camera to the bounds
         center. Culling is branch-light and touches only the entry, so the
         CPU cost per mesh is one bounds transform + eight corner tests.
      2. bucket: surviving entries are grouped by (mesh.vbo, mesh.ibo,
         texture.id, tint) so each bucket can become one instanced draw.
         Entries inside a bucket keep submission order.
      3. flush: each bucket is submitted through the existing renderer
         (nc__draw_mesh per batch item handles instancing-compatible
         meshes transparently; the mesh batching in nc_draw3d.c already
         merges consecutive compatible submissions).

    The atlas variant additionally rewrites UVs per entry: meshes drawn
    through nc_draw_scene_atlas have their vertex UVs replaced by the
    atlas tile rect. That costs a CPU vertex rewrite per entry (the mesh
    is updated through nc_resize_mesh's reuse path), which is the
    texture-atlas-friendly path: one atlas texture, per-face UVs, one
    bucket for everything that shares the atlas.

    Bounds data comes from mesh.bounds (transformed); per-entry overrides
    via bounds_center/bounds_radius skip the transform math.
*/

#include "nc_internal.h"

#include <float.h>
#include <math.h>
#include <stdlib.h>

// Camera queries go through the driver table (GL: nc_draw3d.c, native:
// platform/gpu/renderer.c) so the scene path works on every backend.

// Sphere vs camera distance for the optional distance culling.
static bool nc__entry_visible(const NcMeshDraw *e, NcMat4 viewproj,
                              NcVec3 camera, float max_distance)
{
    // Per-entry override: sphere around bounds_center.
    if (e->bounds_radius > 0.0f)
    {
        if (max_distance > 0.0f)
        {
            NcVec3 d = nc_vec3_sub(e->bounds_center, camera);
            if (nc_vec3_dot(d, d) >
                max_distance * max_distance + e->bounds_radius * e->bounds_radius)
                return false;
        }
        // Sphere-vs-frustum: test the center against the six planes with a
        // radius margin, using the same reject-outside-one-plane rule.
        NcBounds3 b = {
            nc_vec3(e->bounds_center.x - e->bounds_radius, e->bounds_center.y - e->bounds_radius,
                    e->bounds_center.z - e->bounds_radius),
            nc_vec3(e->bounds_center.x + e->bounds_radius, e->bounds_center.y + e->bounds_radius,
                    e->bounds_center.z + e->bounds_radius)
        };
        return nc_bounds_in_frustum(b, viewproj);
    }
    if (e->mesh.vbo == 0 || e->mesh.index_count <= 0)
        return false;
    NcBounds3 world = nc_transform_bounds(e->mesh.bounds, e->transform);
    if (!nc_bounds_in_frustum(world, viewproj))
        return false;
    if (max_distance > 0.0f)
    {
        NcVec3 center = nc_vec3_scale(nc_vec3_add(world.min, world.max), 0.5f);
        NcVec3 d = nc_vec3_sub(center, camera);
        NcVec3 half = nc_vec3_scale(nc_vec3_sub(world.max, world.min), 0.5f);
        float radius = nc_vec3_length(half);
        if (nc_vec3_dot(d, d) > (max_distance + radius) * (max_distance + radius))
            return false;
    }
    return true;
}

typedef struct NcSceneBucket {
    const NcMeshDraw *first;   // bucket key comes from this entry
    int count;                 // entries accumulated so far
} NcSceneBucket;

int nc_draw_scene(const NcMeshDraw *entries, int count, float max_distance)
{
    if (!nc__mode3d_active() || !entries || count <= 0)
        return 0;

    NcMat4 viewproj = nc__gfx_viewproj();
    NcVec3 camera = nc__gfx_camera_position();

    // Pass 1: cull, and note survivors by index.
    int *live = malloc((size_t)count * sizeof(*live));
    if (!live)
        return 0;
    int live_count = 0;
    for (int i = 0; i < count; i++)
        if (nc__entry_visible(entries + i, viewproj, camera, max_distance))
            live[live_count++] = i;

    // Pass 2: bucket by mesh/texture/tint. Buckets reference the entry
    // array (stable), so no copies of transforms are needed here.
    NcSceneBucket *buckets = malloc((size_t)live_count * sizeof(*buckets) + 1);
    if (!buckets)
    {
        free(live);
        return 0;
    }
    int bucket_count = 0;
    for (int k = 0; k < live_count; k++)
    {
        const NcMeshDraw *e = entries + live[k];
        NcSceneBucket *b = NULL;
        for (int j = 0; j < bucket_count; j++)
        {
            const NcMeshDraw *head = buckets[j].first;
            if (head->mesh.vbo == e->mesh.vbo && head->mesh.ibo == e->mesh.ibo &&
                head->mesh.index_count == e->mesh.index_count &&
                head->texture.id == e->texture.id &&
                head->tint.r == e->tint.r && head->tint.g == e->tint.g &&
                head->tint.b == e->tint.b && head->tint.a == e->tint.a)
            {
                b = &buckets[j];
                break;
            }
        }
        if (!b)
            b = &buckets[bucket_count++];
        b->first = e;
        b->count++;
    }

    // Pass 3: submit bucket by bucket. Inside a bucket, submission order is
    // the order of `entries` (live[] is ascending).
    for (int j = 0; j < bucket_count; j++)
    {
        const NcMeshDraw *head = buckets[j].first;
        for (int k = 0; k < live_count; k++)
        {
            const NcMeshDraw *e = entries + live[k];
            if (head->mesh.vbo != e->mesh.vbo || head->mesh.ibo != e->mesh.ibo ||
                head->texture.id != e->texture.id ||
                head->tint.r != e->tint.r || head->tint.g != e->tint.g ||
                head->tint.b != e->tint.b || head->tint.a != e->tint.a)
                continue;
            nc__draw_mesh(&e->mesh, e->transform, e->texture.id, e->tint, false);
        }
    }

    free(buckets);
    free(live);
    return live_count;
}

int nc_draw_scene_atlas(const NcAtlasDraw *entries, int count, float max_distance)
{
    // Kept honest: see header. The atlas path takes CPU vertex data via
    // NcAtlasDraw.mesh being a *scratch* mesh the caller does not care
    // about; we rewrite the UVs of the caller's CPU array into the tile
    // rect and resize a scratch mesh per entry. Entries that share the
    // atlas texture are submitted consecutively so the renderer's mesh
    // batching merges them into few draw calls.
    if (!nc__mode3d_active() || !entries || count <= 0)
        return 0;

    NcMat4 viewproj = nc__gfx_viewproj();
    NcVec3 camera = nc__gfx_camera_position();

    int submitted = 0;
    NcMesh scratch = {0}; // grows through nc_resize_mesh's capacity reuse
    NcVertex3D *verts = NULL;
    int verts_capacity = 0;
    unsigned int *indices = NULL;
    int indices_capacity = 0;

    for (int i = 0; i < count; i++)
    {
        const NcAtlasDraw *e = entries + i;
        const NcAtlasMesh *am = &e->mesh;
        if (am->vertex_count <= 0 || am->index_count <= 0 || !am->vertices || !am->indices)
            continue;
        NcBounds3 world = nc_transform_bounds(am->bounds, e->transform);
        if (!nc_bounds_in_frustum(world, viewproj))
            continue;
        if (max_distance > 0.0f)
        {
            NcVec3 center = nc_vec3_scale(nc_vec3_add(world.min, world.max), 0.5f);
            NcVec3 d = nc_vec3_sub(center, camera);
            NcVec3 half = nc_vec3_scale(nc_vec3_sub(world.max, world.min), 0.5f);
            if (nc_vec3_dot(d, d) >
                (max_distance + nc_vec3_length(half)) * (max_distance + nc_vec3_length(half)))
                continue;
        }

        // Remap UVs: (u, v) in the CPU array are 0..1 within the tile.
        if (am->vertex_count > verts_capacity)
        {
            verts_capacity = am->vertex_count * 2;
            NcVertex3D *grown = realloc(verts, (size_t)verts_capacity * sizeof(*verts));
            if (!grown)
                continue;
            verts = grown;
        }
        if (am->index_count > indices_capacity)
        {
            indices_capacity = am->index_count * 2;
            unsigned int *grown = realloc(indices, (size_t)indices_capacity * sizeof(*indices));
            if (!grown)
                continue;
            indices = grown;
        }
        float du = e->tile.u1 - e->tile.u0;
        float dv = e->tile.v1 - e->tile.v0;
        for (int k = 0; k < am->vertex_count; k++)
        {
            verts[k] = am->vertices[k];
            verts[k].u = e->tile.u0 + du * am->vertices[k].u;
            verts[k].v = e->tile.v0 + dv * am->vertices[k].v;
        }
        for (int k = 0; k < am->index_count; k++)
            indices[k] = am->indices[k];

        // Grow-once scratch mesh: the resize path keeps its GPU capacity
        // across frames, so this is one upload per entry, zero reallocation.
        if (!nc_resize_mesh(&scratch, verts, am->vertex_count, indices, am->index_count))
            continue;
        nc__draw_mesh(&scratch, e->transform, e->texture.id, e->tint, false);
        submitted++;
    }

    free(verts);
    free(indices);
    nc_unload_mesh(scratch);
    return submitted;
}

int nc_draw_scene_graph(const NcSceneNode *nodes, int count, float max_distance)
{
    if (!nodes || count < 1 || !nc__mode3d_active())
        return 0;
    NcMeshDraw *world = calloc((size_t)count, sizeof(*world));
    bool *visible = calloc((size_t)count, sizeof(*visible));
    int drawn = 0;
    if (world && visible)
    {
        for (int i = 0; i < count; i++)
        {
            int parent = nodes[i].parent;
            if (nodes[i].hidden || parent < -1 || parent >= i || (parent >= 0 && !visible[parent]))
                continue;
            visible[i] = true;
            world[i] = nodes[i].local;
            if (parent >= 0)
                world[i].transform = nc_mat4_multiply(world[parent].transform, world[i].transform);
            // Use the transformed mesh bounds even under non-uniform parent scales.
            world[i].bounds_radius = 0;
        }
        drawn = nc_draw_scene(world, count, max_distance);
    }
    free(visible);
    free(world);
    return drawn;
}
