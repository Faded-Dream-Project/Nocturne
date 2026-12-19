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

bool nc_update_mesh_vertices(NcMesh *mesh, const NcVertex3D *vertices, int count)
{
    if (!nc.ready || !mesh || !mesh->vbo || !vertices || count <= 0 ||
        count != mesh->vertex_count || (size_t)count > (size_t)PTRDIFF_MAX / sizeof(*vertices) ||
        !nc_gl.IsBuffer(mesh->vbo))
        return false;
    nc__flush_mesh_batch();
    nc_gl.BindBuffer(GL_ARRAY_BUFFER, mesh->vbo);
    nc_gl.BufferSubData(GL_ARRAY_BUFFER, 0, (GLsizeiptr)(count * sizeof(*vertices)), vertices);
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
