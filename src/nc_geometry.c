/*
    nc_geometry.c - indexed geometry, surface frames, bounds and terrain.
    CPU helpers can run before a window is opened.
*/

#include "nc_internal.h"

#include <limits.h>
#include <math.h>
#include <stdlib.h>

static NcVec3 nc__position(const NcVertex3D *v)
{
    return nc_vec3(v->x, v->y, v->z);
}

static bool nc__valid_triangles(const NcVertex3D *vertices, int count,
                                const unsigned int *indices, int n)
{
    if (!vertices || !indices || count < 1 || n < 3 || n % 3 ||
        (size_t)count > (size_t)PTRDIFF_MAX / sizeof(*vertices) ||
        (size_t)n > (size_t)PTRDIFF_MAX / sizeof(*indices))
        return false;
    for (int i = 0; i < n; i++)
        if (indices[i] >= (unsigned int)count)
            return false;
    return true;
}

static void nc__extend_bounds(NcBounds3 *b, NcVec3 point)
{
    b->min.x = fminf(b->min.x, point.x);
    b->min.y = fminf(b->min.y, point.y);
    b->min.z = fminf(b->min.z, point.z);
    b->max.x = fmaxf(b->max.x, point.x);
    b->max.y = fmaxf(b->max.y, point.y);
    b->max.z = fmaxf(b->max.z, point.z);
}

NcBounds3 nc__mesh_bounds(const NcVertex3D *vertices, int count)
{
    NcVec3 start = nc__position(vertices);
    NcBounds3 b = { start, start };
    for (int i = 1; i < count; i++)
        nc__extend_bounds(&b, nc__position(vertices + i));
    return b;
}

static NcVec3 nc__box_corner(NcBounds3 b, int i)
{
    return nc_vec3(i & 1 ? b.max.x : b.min.x, i & 2 ? b.max.y : b.min.y,
                   i & 4 ? b.max.z : b.min.z);
}

NcBounds3 nc_transform_bounds(NcBounds3 bounds, NcMat4 transform)
{
    NcVec3 start = nc_vec3_transform(transform, bounds.min);
    NcBounds3 result = { start, start };
    for (int i = 1; i < 8; i++)
        nc__extend_bounds(&result, nc_vec3_transform(transform, nc__box_corner(bounds, i)));
    return result;
}

bool nc_bounds_in_frustum(NcBounds3 bounds, NcMat4 view_projection)
{
    // Reject only if all corners lie outside the same clip plane.
    const float *m = view_projection.m;
    unsigned int outside = 63;
    for (int i = 0; i < 8 && outside; i++)
    {
        NcVec3 p = nc__box_corner(bounds, i);
        float x = m[0]*p.x + m[4]*p.y + m[8]*p.z + m[12];
        float y = m[1]*p.x + m[5]*p.y + m[9]*p.z + m[13];
        float z = m[2]*p.x + m[6]*p.y + m[10]*p.z + m[14];
        float w = m[3]*p.x + m[7]*p.y + m[11]*p.z + m[15];
        outside &= (x < -w) | ((x > w) << 1) | ((y < -w) << 2) |
                   ((y > w) << 3) | ((z < -w) << 4) | ((z > w) << 5);
    }
    return outside == 0;
}

NcMesh nc_upload_mesh(const NcVertex3D *vertices, int count, const unsigned int *indices,
                      int index_count)
{
    if (!nc.ready || !nc__valid_triangles(vertices, count, indices, index_count))
        return (NcMesh){0};
    NcMeshBuilder b = { (NcVertex3D *)vertices, count, count,
                        (unsigned int *)indices, index_count, index_count };
    return nc__mesh_upload(&b);
}

bool nc_resize_mesh(NcMesh *mesh, const NcVertex3D *vertices, int vertex_count,
                    const unsigned int *indices, int index_count)
{
    if (!nc.ready || !mesh)
        return false;
    if (mesh->vbo == 0 && mesh->ibo == 0)
    {
        // No buffers yet: an empty mesh can be grown into existence.
        if (vertex_count <= 0 || index_count < 3 || !vertices || !indices)
        {
            nc_log(NC_LOG_ERROR, "nc_resize_mesh: nothing to build from");
            return false;
        }
    }
    else if (!nc__mesh_token_live(mesh))
    {
        nc_log(NC_LOG_WARNING, "nc_resize_mesh: mesh was already unloaded");
        return false;
    }
    if (vertex_count < 0 || index_count < 0 || (vertex_count && !vertices) ||
        (index_count && !indices) || index_count % 3 ||
        (size_t)vertex_count > (size_t)PTRDIFF_MAX / sizeof(*vertices) ||
        (size_t)index_count > (size_t)PTRDIFF_MAX / sizeof(*indices))
    {
        nc_log(NC_LOG_ERROR, "nc_resize_mesh: invalid sizes or pointers");
        return false;
    }
    for (int i = 0; i < index_count; i++)
        if (indices[i] >= (unsigned int)vertex_count)
        {
            nc_log(NC_LOG_ERROR, "nc_resize_mesh: index %u out of range", indices[i]);
            return false;
        }

    // Owner record carries the capacities; minted on first upload.
    NcResMeshOwner *owner = NULL;
    if (mesh->token)
        owner = nc__res_validate(mesh->token, NC_RES_TAG_MESH);
    if (!owner)
    {
        if (mesh->token)
        {
            nc_log(NC_LOG_WARNING, "nc_resize_mesh: mesh was already unloaded");
            return false;
        }
        owner = malloc(sizeof(*owner));
        if (!owner)
            return false;
        owner->vbo = mesh->vbo;
        owner->ibo = mesh->ibo;
        owner->vertex_count = mesh->vertex_count;
        owner->index_count = mesh->index_count;
        owner->vbo_capacity = 0;
        owner->ibo_capacity = 0;
    }

    size_t vbytes = (size_t)vertex_count * sizeof(*vertices);
    size_t ibytes = (size_t)index_count * sizeof(*indices);

    // Vertex buffer: reuse when the data fits, reallocate geometrically.
    if (mesh->vbo && (int)vbytes <= owner->vbo_capacity && vbytes)
    {
        nc__gfx_update_buffer(mesh->vbo, vertices, vbytes);
    }
    else
    {
        // Grow from the old capacity or start at the needed size; doubling
        // means a voxel chunk rebuilt every frame usually reuses storage.
        int capacity = owner->vbo_capacity ? owner->vbo_capacity : (int)vbytes;
        while (capacity < (int)vbytes)
            capacity *= 2;
        unsigned int new_vbo = nc__gfx_buffer_storage(vertices, vbytes, (size_t)capacity, false);
        if (new_vbo)
        {
            if (mesh->vbo)
                nc__gfx_free_buffer(mesh->vbo);
            mesh->vbo = new_vbo;
            owner->vbo_capacity = capacity;
        }
    }

    // Index buffer: same policy.
    if (mesh->ibo && (int)ibytes <= owner->ibo_capacity && ibytes)
    {
        nc__gfx_update_buffer(mesh->ibo, indices, ibytes);
    }
    else
    {
        int capacity = owner->ibo_capacity ? owner->ibo_capacity : (int)ibytes;
        while (capacity < (int)ibytes)
            capacity *= 2;
        unsigned int new_ibo = nc__gfx_buffer_storage(indices, ibytes, (size_t)capacity, true);
        if (new_ibo)
        {
            if (mesh->ibo)
                nc__gfx_free_buffer(mesh->ibo);
            mesh->ibo = new_ibo;
            owner->ibo_capacity = capacity;
        }
    }

    // Bounds and counts from the new data.
    if (vertex_count)
        mesh->bounds = nc__mesh_bounds(vertices, vertex_count);
    mesh->vertex_count = vertex_count;
    mesh->index_count = index_count;
    owner->vertex_count = vertex_count;
    owner->index_count = index_count;

    // The owner record must match what a stale copy of the struct would
    // carry, so keep it in sync and rebind the same token.
    owner->vbo = mesh->vbo;
    owner->ibo = mesh->ibo;
    if (!mesh->token)
        mesh->token = nc__res_register(NC_RES_TAG_MESH, owner);
    else
        nc__res_rebind(mesh->token, NC_RES_TAG_MESH, owner);
    return mesh->vbo != 0 && mesh->ibo != 0;
}

bool nc_update_mesh_vertices(NcMesh *mesh, const NcVertex3D *vertices, int count)
{
    if (!nc.ready || !mesh || !mesh->vbo || !vertices || count <= 0 ||
        count != mesh->vertex_count || (size_t)count > (size_t)PTRDIFF_MAX / sizeof(*vertices))
        return false;
    if (!nc__mesh_token_live(mesh))
    {
        nc_log(NC_LOG_WARNING, "nc_update_mesh_vertices: mesh was already unloaded");
        return false;
    }
    if (!nc__gfx_update_buffer(mesh->vbo, vertices, (size_t)count * sizeof(*vertices)))
        return false;
    mesh->bounds = nc__mesh_bounds(vertices, count);
    return true;
}

bool nc_generate_normals(NcVertex3D *v, int count, const unsigned int *indices, int n)
{
    if (!nc__valid_triangles(v, count, indices, n))
        return false;
    for (int i = 0; i < count; i++)
        v[i].nx = v[i].ny = v[i].nz = 0;
    for (int i = 0; i < n; i += 3)
    {
        NcVec3 a = nc__position(&v[indices[i]]);
        NcVec3 b = nc__position(&v[indices[i+1]]);
        NcVec3 c = nc__position(&v[indices[i+2]]);
        NcVec3 normal = nc_vec3_cross(nc_vec3_sub(b, a), nc_vec3_sub(c, a));
        for (int k = 0; k < 3; k++)
        {
            NcVertex3D *p = &v[indices[i+k]];
            p->nx += normal.x;
            p->ny += normal.y;
            p->nz += normal.z;
        }
    }
    for (int i = 0; i < count; i++)
    {
        NcVec3 normal = nc_vec3_normalize(nc_vec3(v[i].nx, v[i].ny, v[i].nz));
        v[i].nx = normal.x;
        v[i].ny = normal.y;
        v[i].nz = normal.z;
    }
    return true;
}

bool nc_generate_tangents(const NcVertex3D *v, int count, const unsigned int *indices,
                          int n, NcVec4 *out)
{
    if (!out || !nc__valid_triangles(v, count, indices, n))
        return false;
    NcVec3 *t = calloc((size_t)count, 2 * sizeof(*t));
    if (!t)
        return false;
    NcVec3 *bitangent = t + count;
    for (int i = 0; i < n; i += 3)
    {
        const NcVertex3D *a = &v[indices[i]], *b = &v[indices[i+1]], *c = &v[indices[i+2]];
        NcVec3 ab = nc_vec3_sub(nc__position(b), nc__position(a));
        NcVec3 ac = nc_vec3_sub(nc__position(c), nc__position(a));
        float u1 = b->u - a->u, v1 = b->v - a->v;
        float u2 = c->u - a->u, v2 = c->v - a->v;
        float det = u1*v2 - u2*v1;
        if (fabsf(det) < 1e-10f)
            continue;
        NcVec3 s = nc_vec3_sub(nc_vec3_scale(ab, v2/det), nc_vec3_scale(ac, v1/det));
        NcVec3 d = nc_vec3_sub(nc_vec3_scale(ac, u1/det), nc_vec3_scale(ab, u2/det));
        for (int k = 0; k < 3; k++)
        {
            unsigned int j = indices[i+k];
            t[j] = nc_vec3_add(t[j], s);
            bitangent[j] = nc_vec3_add(bitangent[j], d);
        }
    }
    for (int i = 0; i < count; i++)
    {
        NcVec3 normal = nc_vec3_normalize(nc_vec3(v[i].nx, v[i].ny, v[i].nz));
        NcVec3 projection = nc_vec3_scale(normal, nc_vec3_dot(t[i], normal));
        NcVec3 axis = nc_vec3_normalize(nc_vec3_sub(t[i], projection));
        float sign = nc_vec3_dot(nc_vec3_cross(normal, axis), bitangent[i]) < 0 ? -1.0f : 1.0f;
        out[i] = nc_vec4(axis.x, axis.y, axis.z, sign);
    }
    free(t);
    return true;
}

NcMesh nc_gen_mesh_heightmap(NcImage image, NcVec3 size)
{
    NcMesh mesh = {0};
    int w = image.width, h = image.height;
    if (!nc.ready || !image.pixels || w < 2 || h < 2 || (int64_t)w*h > INT_MAX / 6 ||
        !(size.x > 0) || !(size.z > 0))
        return mesh;
    int count = w * h, n = (w - 1) * (h - 1) * 6;
    NcVertex3D *v = calloc((size_t)count, sizeof(*v));
    unsigned int *indices = calloc((size_t)n, sizeof(*indices));
    if (v && indices)
    {
        int k = 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++)
            {
                int i = y * w + x;
                float u = (float)x / (w-1), t = (float)y / (h-1);
                NcColor c = image.pixels[i];
                float elevation = (c.r * 0.2126f + c.g * 0.7152f + c.b * 0.0722f) / 255.0f;
                v[i] = (NcVertex3D){ (u-0.5f)*size.x, elevation*size.y, (t-0.5f)*size.z,
                                     0, 0, 0, u, t, 1, 1, 1, 1 };
                if (x + 1 == w || y + 1 == h)
                    continue;
                indices[k++] = i;     indices[k++] = i+w; indices[k++] = i+1;
                indices[k++] = i+1;   indices[k++] = i+w; indices[k++] = i+w+1;
            }
        if (nc_generate_normals(v, count, indices, n))
            mesh = nc_upload_mesh(v, count, indices, n);
    }
    free(indices);
    free(v);
    return mesh;
}

// Test both windings in world space so nonuniform scales preserve hit distances.
NcRayHit nc_ray_vs_mesh(NcVec3 origin, NcVec3 direction, float limit,
                        const NcVertex3D *vertices, int count, const unsigned *indices,
                        int index_count, NcMat4 transform, int *triangle)
{
    NcRayHit best = {0};
    if (triangle)
        *triangle = -1;
    if (!nc__valid_triangles(vertices,count,indices,index_count))
        return best;
    for (int i = 0; i < index_count; i += 3)
    {
        NcVec3 p[3];
        for (int j = 0; j < 3; ++j)
            p[j] = nc_vec3_transform(transform,nc__position(vertices + indices[i+j]));
        NcRayHit hit = nc_ray_vs_triangle(origin,direction,p[0],p[1],p[2],limit);
        if (hit.hit && (!best.hit || hit.distance < best.distance))
        {
            best = hit;
            limit = hit.distance;
            if (triangle)
                *triangle = i/3;
        }
    }
    return best;
}
