/*
    nc_mesh.c - mesh generation and OBJ loading

    Meshes live on the GPU: a generator builds vertices/indices on the CPU,
    uploads them once and hands back the buffer ids. The OBJ parser is a
    small, deliberate subset of the format: v/vt/vn, faces with v/vt/vn
    triplets (any of the three parts optional), polygons triangulated with
    a fan, relative and absolute indices.
*/

#include "nc_internal.h"
#include "nc_gl.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

//----------------------------------------------------------------------------------
// Mesh builder
//----------------------------------------------------------------------------------

void nc__mesh_builder_init(NcMeshBuilder *b)
{
    b->vertices = NULL;
    b->vertex_count = 0;
    b->vertex_capacity = 0;
    b->indices = NULL;
    b->index_count = 0;
    b->index_capacity = 0;
}

void nc__mesh_builder_free(NcMeshBuilder *b)
{
    free(b->vertices);
    free(b->indices);
    nc__mesh_builder_init(b);
}

static void nc__builder_grow_vertices(NcMeshBuilder *b, int need)
{
    if (b->vertex_count + need <= b->vertex_capacity)
        return;
    int capacity = (b->vertex_capacity == 0) ? 256 : b->vertex_capacity * 2;
    while (capacity < b->vertex_count + need)
        capacity *= 2;
    b->vertices = (NcVertex3D *)realloc(b->vertices, (size_t)capacity * sizeof(NcVertex3D));
    b->vertex_capacity = capacity;
}

static void nc__builder_grow_indices(NcMeshBuilder *b, int need)
{
    if (b->index_count + need <= b->index_capacity)
        return;
    int capacity = (b->index_capacity == 0) ? 512 : b->index_capacity * 2;
    while (capacity < b->index_count + need)
        capacity *= 2;
    b->indices = (unsigned int *)realloc(b->indices, (size_t)capacity * sizeof(unsigned int));
    b->index_capacity = capacity;
}

void nc__mesh_builder_vertex(NcMeshBuilder *b, NcVertex3D v)
{
    nc__builder_grow_vertices(b, 1);
    b->vertices[b->vertex_count++] = v;
}

void nc__mesh_builder_index(NcMeshBuilder *b, unsigned int index)
{
    nc__builder_grow_indices(b, 1);
    b->indices[b->index_count++] = index;
}

NcMesh nc__mesh_upload(const NcMeshBuilder *b)
{
    NcMesh mesh = {0};
    if (b->vertex_count == 0 || b->index_count == 0)
        return mesh;

    mesh.vertex_count = b->vertex_count;
    mesh.index_count = b->index_count;

    nc_gl.GenBuffers(1, &mesh.vbo);
    nc_gl.BindBuffer(GL_ARRAY_BUFFER, mesh.vbo);
    nc_gl.BufferData(GL_ARRAY_BUFFER, (GLsizeiptr)(b->vertex_count * sizeof(NcVertex3D)),
                     b->vertices, GL_STATIC_DRAW);

    nc_gl.GenBuffers(1, &mesh.ibo);
    nc_gl.BindBuffer(GL_ELEMENT_ARRAY_BUFFER, mesh.ibo);
    nc_gl.BufferData(GL_ELEMENT_ARRAY_BUFFER, (GLsizeiptr)(b->index_count * sizeof(unsigned int)),
                     b->indices, GL_STATIC_DRAW);
    return mesh;
}

static NcVertex3D nc__vertex3d(float x, float y, float z, float nx, float ny, float nz,
                               float u, float v, NcColor color)
{
    NcVertex3D out;
    out.x = x; out.y = y; out.z = z;
    out.nx = nx; out.ny = ny; out.nz = nz;
    out.u = u; out.v = v;
    out.r = color.r / 255.0f;
    out.g = color.g / 255.0f;
    out.b = color.b / 255.0f;
    out.a = color.a / 255.0f;
    return out;
}

//----------------------------------------------------------------------------------
// Generators
//----------------------------------------------------------------------------------

NcMesh nc_gen_mesh_cube(void)
{
    // 4 vertices per face; normals point outward.
    static const float faces[6][12] = {
        // +X                                              UV mapping of corners
        { 0.5f, -0.5f, -0.5f,  0.5f, -0.5f, 0.5f,  0.5f,  0.5f, 0.5f,  0.5f,  0.5f, -0.5f },
        // -X
        { -0.5f, -0.5f, 0.5f, -0.5f, -0.5f, -0.5f, -0.5f,  0.5f, -0.5f, -0.5f,  0.5f,  0.5f },
        // +Y
        { -0.5f, 0.5f, 0.5f,   0.5f, 0.5f, 0.5f,   0.5f, 0.5f, -0.5f,  -0.5f, 0.5f, -0.5f },
        // -Y
        { -0.5f, -0.5f, -0.5f, 0.5f, -0.5f, -0.5f, 0.5f, -0.5f, 0.5f,  -0.5f, -0.5f, 0.5f },
        // +Z
        { -0.5f, -0.5f, 0.5f,  0.5f, -0.5f, 0.5f,  0.5f, 0.5f, 0.5f,   -0.5f, 0.5f, 0.5f },
        // -Z
        { 0.5f, -0.5f, -0.5f, -0.5f, -0.5f, -0.5f, -0.5f, 0.5f, -0.5f, 0.5f, 0.5f, -0.5f },
    };
    static const float normals[6][3] = {
        { 1, 0, 0 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, -1, 0 }, { 0, 0, 1 }, { 0, 0, -1 },
    };

    NcMeshBuilder b;
    nc__mesh_builder_init(&b);
    NcColor white = NC_WHITE;

    for (int f = 0; f < 6; f++)
    {
        unsigned int base = (unsigned int)b.vertex_count;
        for (int c = 0; c < 4; c++)
        {
            const float *corner = &faces[f][c * 3];
            float u = (c == 0 || c == 3) ? 0.0f : 1.0f;
            float v = (c < 2) ? 1.0f : 0.0f;
            nc__mesh_builder_vertex(&b, nc__vertex3d(corner[0], corner[1], corner[2],
                                                     normals[f][0], normals[f][1], normals[f][2],
                                                     u, v, white));
        }
        nc__mesh_builder_index(&b, base + 0);
        nc__mesh_builder_index(&b, base + 1);
        nc__mesh_builder_index(&b, base + 2);
        nc__mesh_builder_index(&b, base + 0);
        nc__mesh_builder_index(&b, base + 2);
        nc__mesh_builder_index(&b, base + 3);
    }

    NcMesh mesh = nc__mesh_upload(&b);
    nc__mesh_builder_free(&b);
    return mesh;
}

NcMesh nc_gen_mesh_sphere(int segments)
{
    if (segments < 4)
        segments = 24;

    NcMeshBuilder b;
    nc__mesh_builder_init(&b);
    NcColor white = NC_WHITE;

    // Rings from top (y=1) to bottom (y=-1); seams share UVs of 0..1.
    for (int y = 0; y <= segments; y++)
    {
        float v = (float)y / segments;                       // 0 top, 1 bottom
        float phi = v * (float)NC_PI_INTERNAL;               // 0..pi
        for (int x = 0; x <= segments; x++)
        {
            float u = (float)x / segments;
            float theta = u * 2.0f * (float)NC_PI_INTERNAL;
            float nx = sinf(phi) * cosf(theta);
            float ny = cosf(phi);
            float nz = sinf(phi) * sinf(theta);
            nc__mesh_builder_vertex(&b, nc__vertex3d(nx, ny, nz, nx, ny, nz, u, v, white));
        }
    }

    for (int y = 0; y < segments; y++)
    {
        for (int x = 0; x < segments; x++)
        {
            unsigned int a = (unsigned int)(y * (segments + 1) + x);
            unsigned int bix = a + 1;
            unsigned int c = a + (unsigned int)(segments + 1);
            unsigned int d = c + 1;
            nc__mesh_builder_index(&b, a);
            nc__mesh_builder_index(&b, bix);
            nc__mesh_builder_index(&b, d);
            nc__mesh_builder_index(&b, a);
            nc__mesh_builder_index(&b, d);
            nc__mesh_builder_index(&b, c);
        }
    }

    NcMesh mesh = nc__mesh_upload(&b);
    nc__mesh_builder_free(&b);
    return mesh;
}

NcMesh nc_gen_mesh_plane(int slices)
{
    if (slices < 1)
        slices = 1;

    NcMeshBuilder b;
    nc__mesh_builder_init(&b);
    NcColor white = NC_WHITE;

    // XZ plane, normal up, subdivided for per-vertex lighting.
    for (int z = 0; z <= slices; z++)
    {
        for (int x = 0; x <= slices; x++)
        {
            float u = (float)x / slices;
            float v = (float)z / slices;
            float px = u * 2.0f - 1.0f;
            float pz = v * 2.0f - 1.0f;
            nc__mesh_builder_vertex(&b, nc__vertex3d(px, 0.0f, pz, 0.0f, 1.0f, 0.0f, u, v, white));
        }
    }

    int row = slices + 1;
    for (int z = 0; z < slices; z++)
    {
        for (int x = 0; x < slices; x++)
        {
            unsigned int a = (unsigned int)(z * row + x);
            nc__mesh_builder_index(&b, a);
            nc__mesh_builder_index(&b, a + 1);
            nc__mesh_builder_index(&b, a + row + 1);
            nc__mesh_builder_index(&b, a);
            nc__mesh_builder_index(&b, a + row + 1);
            nc__mesh_builder_index(&b, a + row);
        }
    }

    NcMesh mesh = nc__mesh_upload(&b);
    nc__mesh_builder_free(&b);
    return mesh;
}

NcMesh nc_gen_mesh_cylinder(int segments)
{
    if (segments < 3)
        segments = 24;

    NcMeshBuilder b;
    nc__mesh_builder_init(&b);
    NcColor white = NC_WHITE;

    // Side ring, bottom to top.
    for (int y = 0; y <= 1; y++)
    {
        for (int x = 0; x <= segments; x++)
        {
            float u = (float)x / segments;
            float theta = u * 2.0f * (float)NC_PI_INTERNAL;
            float cx = cosf(theta);
            float cz = sinf(theta);
            nc__mesh_builder_vertex(&b, nc__vertex3d(cx, (float)y - 0.5f, cz, cx, 0.0f, cz, u, (float)y, white));
        }
    }

    for (int x = 0; x < segments; x++)
    {
        unsigned int a = (unsigned int)x;
        unsigned int bix = a + 1;
        unsigned int c = a + (unsigned int)(segments + 1);
        unsigned int d = c + 1;
        nc__mesh_builder_index(&b, a);
        nc__mesh_builder_index(&b, bix);
        nc__mesh_builder_index(&b, d);
        nc__mesh_builder_index(&b, a);
        nc__mesh_builder_index(&b, d);
        nc__mesh_builder_index(&b, c);
    }

    // Caps: center vertex + ring.
    int ring_base = b.vertex_count;
    for (int x = 0; x <= segments; x++)
    {
        float u = (float)x / segments;
        float theta = u * 2.0f * (float)NC_PI_INTERNAL;
        nc__mesh_builder_vertex(&b, nc__vertex3d(cosf(theta), -0.5f, sinf(theta), 0.0f, -1.0f, 0.0f, u, 0.0f, white));
    }
    int bottom_center = b.vertex_count;
    nc__mesh_builder_vertex(&b, nc__vertex3d(0.0f, -0.5f, 0.0f, 0.0f, -1.0f, 0.0f, 0.5f, 0.5f, white));
    for (int x = 0; x < segments; x++)
    {
        nc__mesh_builder_index(&b, (unsigned int)bottom_center);
        nc__mesh_builder_index(&b, (unsigned int)(ring_base + x));
        nc__mesh_builder_index(&b, (unsigned int)(ring_base + x + 1));
    }

    ring_base = b.vertex_count;
    for (int x = 0; x <= segments; x++)
    {
        float u = (float)x / segments;
        float theta = u * 2.0f * (float)NC_PI_INTERNAL;
        nc__mesh_builder_vertex(&b, nc__vertex3d(cosf(theta), 0.5f, sinf(theta), 0.0f, 1.0f, 0.0f, u, 0.0f, white));
    }
    int top_center = b.vertex_count;
    nc__mesh_builder_vertex(&b, nc__vertex3d(0.0f, 0.5f, 0.0f, 0.0f, 1.0f, 0.0f, 0.5f, 0.5f, white));
    for (int x = 0; x < segments; x++)
    {
        nc__mesh_builder_index(&b, (unsigned int)top_center);
        nc__mesh_builder_index(&b, (unsigned int)(ring_base + x + 1));
        nc__mesh_builder_index(&b, (unsigned int)(ring_base + x));
    }

    NcMesh mesh = nc__mesh_upload(&b);
    nc__mesh_builder_free(&b);
    return mesh;
}

void nc_unload_mesh(NcMesh mesh)
{
    if (mesh.vbo != 0 || mesh.ibo != 0)
    {
        nc__flush_batch();
        if (mesh.vbo != 0)
            nc_gl.DeleteBuffers(1, &mesh.vbo);
        if (mesh.ibo != 0)
            nc_gl.DeleteBuffers(1, &mesh.ibo);
    }
}

//----------------------------------------------------------------------------------
// OBJ loading
//----------------------------------------------------------------------------------

typedef struct NcObjVectors {
    float *v;   int v_count;     // positions, 3 floats each
    float *vt;  int vt_count;    // UVs, 2 floats each
    float *vn;  int vn_count;    // normals, 3 floats each
    int v_cap, vt_cap, vn_cap;
} NcObjVectors;

static void nc__obj_push(float **array, int *count, int *capacity, int floats)
{
    if (*count + floats > *capacity)
    {
        *capacity = (*capacity == 0) ? 64 : *capacity * 2;
        *array = (float *)realloc(*array, (size_t)*capacity * sizeof(float));
    }
    (*count) += floats;
}

// Parse "f 1/2/3 4/5/6 7/8/9" (parts optional, negative = relative).
static void nc__obj_add_face(NcObjVectors *o, const char *line, NcMeshBuilder *b)
{
    int indices[16][3]; // up to 16 corners per polygon
    int corners = 0;
    const char *p = line + 1; // skip 'f'

    while (*p != '\0' && corners < 16)
    {
        while (*p == ' ' || *p == '\t')
            p++;
        if (*p == '\0' || *p == '\r' || *p == '\n')
            break;

        int v = 0, vt = 0, vn = 0;
        int have_vt = 0, have_vn = 0;
        int n = 0;
        if (sscanf(p, "%d%n", &v, &n) != 1)
            break;
        p += n;

        if (*p == '/')
        {
            p++;
            if (*p != '/' && *p != ' ' && *p != '\0')
            {
                sscanf(p, "%d%n", &vt, &n);
                p += n;
                have_vt = 1;
            }
            if (*p == '/')
            {
                p++;
                if (*p != ' ' && *p != '\0')
                {
                    sscanf(p, "%d%n", &vn, &n);
                    p += n;
                    have_vn = 1;
                }
            }
        }
        (void)have_vt;
        (void)have_vn;

        // Relative indices count backwards from the last defined element.
        if (v < 0)
            v = o->v_count / 3 + v + 1;
        if (vt < 0)
            vt = o->vt_count / 2 + vt + 1;
        if (vn < 0)
            vn = o->vn_count / 3 + vn + 1;

        indices[corners][0] = v;
        indices[corners][1] = vt;
        indices[corners][2] = vn;
        corners++;
    }

    if (corners < 3)
        return;

    // Triangulate with a fan around the first corner.
    for (int t = 1; t + 1 < corners; t++)
    {
        int tri[3][3];
        tri[0][0] = indices[0][0]; tri[0][1] = indices[0][1]; tri[0][2] = indices[0][2];
        tri[1][0] = indices[t][0]; tri[1][1] = indices[t][1]; tri[1][2] = indices[t][2];
        tri[2][0] = indices[t + 1][0]; tri[2][1] = indices[t + 1][1]; tri[2][2] = indices[t + 1][2];

        unsigned int base = (unsigned int)b->vertex_count;
        for (int c = 0; c < 3; c++)
        {
            int vi = tri[c][0] - 1;
            int ti = tri[c][1] - 1;
            int ni = tri[c][2] - 1;

            if (vi < 0 || vi >= o->v_count / 3)
                vi = 0;
            if (ti < 0 || ti >= o->vt_count / 2)
                ti = -1;
            if (ni < 0 || ni >= o->vn_count / 3)
                ni = -1;

            float x = o->v[vi * 3 + 0];
            float y = o->v[vi * 3 + 1];
            float z = o->v[vi * 3 + 2];
            float u = (ti >= 0) ? o->vt[ti * 2 + 0] : 0.0f;
            float w = (ti >= 0) ? o->vt[ti * 2 + 1] : 0.0f;
            float nx = (ni >= 0) ? o->vn[ni * 3 + 0] : 0.0f;
            float ny = (ni >= 0) ? o->vn[ni * 3 + 1] : 1.0f;
            float nz = (ni >= 0) ? o->vn[ni * 3 + 2] : 0.0f;

            NcColor white = NC_WHITE;
            nc__mesh_builder_vertex(b, nc__vertex3d(x, y, z, nx, ny, nz, u, w, white));
        }
        nc__mesh_builder_index(b, base + 0);
        nc__mesh_builder_index(b, base + 1);
        nc__mesh_builder_index(b, base + 2);
    }
}

NcMesh nc_load_mesh_from_obj(const char *path)
{
    NcMesh mesh = {0};
    int size = 0;
    unsigned char *data = nc__read_file(path, &size);
    if (data == NULL)
        return mesh;

    NcObjVectors o = {0};
    NcMeshBuilder b;
    nc__mesh_builder_init(&b);

    char *line = (char *)malloc(1024);
    int pos = 0;
    while (pos < size)
    {
        // Read one line.
        int len = 0;
        while (pos < size && data[pos] != '\n' && len < 1023)
            line[len++] = (char)data[pos++];
        line[len] = '\0';
        if (pos < size)
            pos++; // skip newline

        if (line[0] == 'v' && line[1] == ' ')
        {
            float x, y, z;
            if (sscanf(line + 2, "%f %f %f", &x, &y, &z) == 3)
            {
                nc__obj_push(&o.v, &o.v_count, &o.v_cap, 3);
                int i = o.v_count - 3;
                o.v[i] = x; o.v[i + 1] = y; o.v[i + 2] = z;
            }
        }
        else if (line[0] == 'v' && line[1] == 't' && line[2] == ' ')
        {
            float u, w;
            if (sscanf(line + 3, "%f %f", &u, &w) >= 1)
            {
                nc__obj_push(&o.vt, &o.vt_count, &o.vt_cap, 2);
                int i = o.vt_count - 2;
                o.vt[i] = u; o.vt[i + 1] = w;
            }
        }
        else if (line[0] == 'v' && line[1] == 'n' && line[2] == ' ')
        {
            float x, y, z;
            if (sscanf(line + 3, "%f %f %f", &x, &y, &z) == 3)
            {
                nc__obj_push(&o.vn, &o.vn_count, &o.vn_cap, 3);
                int i = o.vn_count - 3;
                o.vn[i] = x; o.vn[i + 1] = y; o.vn[i + 2] = z;
            }
        }
        else if (line[0] == 'f' && (line[1] == ' ' || line[1] == '\t'))
        {
            nc__obj_add_face(&o, line, &b);
        }
        // o/g/usemtl/s and anything else: ignored (single material per mesh)
    }

    free(line);
    free(o.v);
    free(o.vt);
    free(o.vn);

    if (b.vertex_count == 0)
    {
        nc_log(NC_LOG_ERROR, "nc_load_mesh_from_obj: no geometry in %s", path);
        nc__mesh_builder_free(&b);
        free(data);
        return mesh;
    }

    mesh = nc__mesh_upload(&b);
    nc__mesh_builder_free(&b);
    free(data);
    return mesh;
}
