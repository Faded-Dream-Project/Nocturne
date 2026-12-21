/*
    nc_mesh.c - mesh generation and OBJ loading

    Meshes live on the GPU: a generator builds vertices/indices on the CPU,
    uploads them once and hands back the buffer ids. The OBJ parser is a
    small, deliberate subset of the format: v/vt/vn, faces with v/vt/vn
    triplets (any of the three parts optional), polygons triangulated with
    a fan, relative and absolute indices.
*/

#include "nc_internal.h"

#include <limits.h>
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
    if (!nc.window || b->vertex_count == 0 || b->index_count == 0)
        return mesh;

    mesh.bounds = nc__mesh_bounds(b->vertices, b->vertex_count);
    mesh.vertex_count = b->vertex_count;
    mesh.index_count = b->index_count;

    mesh.vbo = nc__gfx_buffer(b->vertices, (size_t)b->vertex_count * sizeof(NcVertex3D), false);
    mesh.ibo = nc__gfx_buffer(b->indices, (size_t)b->index_count * sizeof(unsigned int), true);
    if (!mesh.vbo || !mesh.ibo)
    {
        nc_unload_mesh(mesh);
        return (NcMesh){0};
    }
    mesh.token = nc__mesh_mint_token(mesh);
    return mesh;
}

// Mesh tokens: the resource-table record mirrors the GPU ids and counts
// the caller will still see in a stale copy of the struct.
unsigned int nc__mesh_mint_token(NcMesh mesh)
{
    NcResMeshOwner *record = malloc(sizeof(*record));
    if (!record)
        return 0;
    record->vbo = mesh.vbo;
    record->ibo = mesh.ibo;
    record->vertex_count = mesh.vertex_count;
    record->index_count = mesh.index_count;
    return nc__res_register(NC_RES_TAG_MESH, record);
}

bool nc__mesh_token_live(const NcMesh *mesh)
{
    if (!mesh->vbo && !mesh->ibo)
        return false;
    if (!mesh->token)
        return true; // hand-built mesh without a token (trusted caller)
    NcResMeshOwner *owner = nc__res_validate(mesh->token, NC_RES_TAG_MESH);
    return owner && owner->vbo == mesh->vbo && owner->ibo == mesh->ibo &&
           owner->vertex_count == mesh->vertex_count &&
           owner->index_count == mesh->index_count;
}

void nc__mesh_token_retire(NcMesh *mesh)
{
    if (!mesh->token)
        return;
    free(nc__res_release(mesh->token, NC_RES_TAG_MESH));
    mesh->token = 0;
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
        if (!nc__mesh_token_live(&mesh))
        {
            nc_log(NC_LOG_WARNING, "nc_unload_mesh: mesh was already unloaded");
            return;
        }
        nc__mesh_token_retire(&mesh);
    }
    if (nc.window && (mesh.vbo != 0 || mesh.ibo != 0))
    {
        nc__flush_batch();
        nc__gfx_free_buffer(mesh.vbo);
        nc__gfx_free_buffer(mesh.ibo);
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
                if (sscanf(p, "%d%n", &vt, &n) != 1)
                    return;
                p += n;
                have_vt = 1;
            }
            if (*p == '/')
            {
                p++;
                if (*p != ' ' && *p != '\0')
                {
                    if (sscanf(p, "%d%n", &vn, &n) != 1)
                        return;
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

    if (corners < 3 || !o->v_count)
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


// A group collects faces using one named material even if the file switches
// back to that material later. Positions and UV indices remain global.
typedef struct NcObjGroup {
    char name[256];
    char map[1024];
    float diffuse[4];
    NcMeshBuilder builder;
    struct NcObjGroup *next;
} NcObjGroup;

static NcObjGroup *nc__obj_group(NcObjGroup **head, const char *name)
{
    while (*head && strcmp((*head)->name, name) != 0)
        head = &(*head)->next;
    if (!*head)
    {
        if (strlen(name) >= sizeof((*head)->name))
            return NULL;
        *head = calloc(1, sizeof(**head));
        if (!*head)
            return NULL;
        strcpy((*head)->name, name);
        for (int i = 0; i < 4; i++)
            (*head)->diffuse[i] = 1;
    }
    return *head;
}

static bool nc__relative_asset(char *out, size_t capacity, const char *base, const char *name)
{
    size_t dir = strlen(base), len = strlen(name);
    while (dir && base[dir-1] != '/' && base[dir-1] != '\\')
        dir--;
    if (!len || dir >= capacity || len >= capacity - dir)
        return false;
    memcpy(out, base, dir);
    memcpy(out + dir, name, len + 1);
    return true;
}

static char *nc__obj_line(char *line)
{
    line[strcspn(line, "#\r\n")] = '\0';
    for (char *p = line; *p; p++)
        if (*p == '\t')
            *p = ' ';
    while (*line == ' ')
        line++;
    size_t len = strlen(line);
    while (len && line[len-1] == ' ')
        line[--len] = '\0';
    return line;
}

static void nc__obj_library(NcObjGroup **groups, const char *obj, const char *name)
{
    char path[1024], raw[2048];
    if (!nc__relative_asset(path, sizeof(path), obj, name))
        return;
    FILE *file = fopen(path, "r");
    if (!file)
        return;
    NcObjGroup *current = NULL;
    while (fgets(raw, sizeof(raw), file))
    {
        char *line = nc__obj_line(raw);
        if (!strncmp(line, "newmtl ", 7))
            current = nc__obj_group(groups, nc__obj_line(line + 7));
        else if (current)
        {
            float *kd = current->diffuse, alpha;
            if (!strncmp(line, "Kd ", 3))
                sscanf(line + 3, "%f %f %f", &kd[0], &kd[1], &kd[2]);
            else if (sscanf(line, "d %f", &alpha) == 1)
                kd[3] = alpha;
            else if (sscanf(line, "Tr %f", &alpha) == 1)
                kd[3] = 1 - alpha;
            else if (!strncmp(line, "map_Kd ", 7))
                nc__relative_asset(current->map, sizeof(current->map), path, nc__obj_line(line + 7));
        }
    }
    fclose(file);
}

static NcModel nc__parse_obj(const char *path, bool materials)
{
    NcModel model = {0};
    if (!nc.ready || !path)
        return model;
    FILE *file = fopen(path, "r");
    if (!file)
        return model;
    NcObjVectors o = {0};
    NcObjGroup *groups = NULL;
    NcObjGroup *current = nc__obj_group(&groups, "");
    bool named = false;
    char raw[4096];
    while (current && fgets(raw, sizeof(raw), file))
    {
        char *line = nc__obj_line(raw);
        if (!strncmp(line, "v ", 2))
        {
            float x, y, z;
            if (sscanf(line + 2, "%f %f %f", &x, &y, &z) == 3)
            {
                nc__obj_push(&o.v, &o.v_count, &o.v_cap, 3);
                int i = o.v_count - 3;
                o.v[i] = x; o.v[i + 1] = y; o.v[i + 2] = z;
            }
        }
        else if (!strncmp(line, "vt ", 3))
        {
            float u, w = 0;
            if (sscanf(line + 3, "%f %f", &u, &w) >= 1)
            {
                nc__obj_push(&o.vt, &o.vt_count, &o.vt_cap, 2);
                int i = o.vt_count - 2;
                o.vt[i] = u; o.vt[i + 1] = w;
            }
        }
        else if (!strncmp(line, "vn ", 3))
        {
            float x, y, z;
            if (sscanf(line + 3, "%f %f %f", &x, &y, &z) == 3)
            {
                nc__obj_push(&o.vn, &o.vn_count, &o.vn_cap, 3);
                int i = o.vn_count - 3;
                o.vn[i] = x; o.vn[i + 1] = y; o.vn[i + 2] = z;
            }
        }
        else if (!strncmp(line, "f ", 2))
            nc__obj_add_face(&o, line, &current->builder);
        else if (materials && !strncmp(line, "mtllib ", 7))
            nc__obj_library(&groups, path, nc__obj_line(line + 7));
        else if (materials && !strncmp(line, "usemtl ", 7))
        {
            current = nc__obj_group(&groups, nc__obj_line(line + 7));
            named = true;
        }
    }
    fclose(file);
    free(o.v);
    free(o.vt);
    free(o.vn);

    int count = 0;
    for (NcObjGroup *g = groups; g; g = g->next)
        if (g->builder.index_count)
            count++;
    if (current && count)
    {
        model.meshes = calloc((size_t)count, sizeof(*model.meshes));
        if (named)
            model.mesh_textures = calloc((size_t)count, sizeof(*model.mesh_textures));
    }
    while (groups)
    {
        NcObjGroup *g = groups;
        groups = g->next;
        NcMeshBuilder *b = &g->builder;
        if (b->index_count && model.meshes && (!named || model.mesh_textures))
        {
            int index = model.mesh_count++;
            if (g->map[0] && model.mesh_textures)
                model.mesh_textures[index] = nc_load_texture(g->map);
            for (int i = 0; i < b->vertex_count; i++)
            {
                NcVertex3D *v = b->vertices + i;
                v->r = g->diffuse[0]; v->g = g->diffuse[1]; v->b = g->diffuse[2];
                v->a = nc_clamp(g->diffuse[3], 0, 1);
                if (g->map[0])
                    v->v = 1 - v->v;
            }
            model.meshes[index] = nc__mesh_upload(b);
        }
        nc__mesh_builder_free(b);
        free(g);
    }
    if (!model.mesh_count)
    {
        nc_unload_model(model);
        return (NcModel){0};
    }
    return nc__model_mint_token(model);
}

// ---------------------------------------------------------------------------
// Mesh level-of-detail: grid clustering decimation.
// ---------------------------------------------------------------------------

// Grid cell coordinates for the vertex welding pass.
typedef struct NcLodCell {
    int x, y, z;
} NcLodCell;

static bool nc__lod_cell_eq(NcLodCell a, NcLodCell b)
{
    return a.x == b.x && a.y == b.y && a.z == b.z;
}

// Cell size from the source bounds' largest extent times factor.
static float nc__lod_cell(const NcVertex3D *vertices, int count, float factor)
{
    if (!vertices || count <= 0)
        return 0;
    NcVec3 lo = {vertices[0].x, vertices[0].y, vertices[0].z};
    NcVec3 hi = lo;
    for (int i = 1; i < count; i++)
    {
        lo.x = fminf(lo.x, vertices[i].x);
        lo.y = fminf(lo.y, vertices[i].y);
        lo.z = fminf(lo.z, vertices[i].z);
        hi.x = fmaxf(hi.x, vertices[i].x);
        hi.y = fmaxf(hi.y, vertices[i].y);
        hi.z = fmaxf(hi.z, vertices[i].z);
    }
    float extent = fmaxf(fmaxf(hi.x - lo.x, hi.y - lo.y), hi.z - lo.z);
    return extent > 0 ? extent * factor : 1.0f;
}

NcMesh nc_mesh_decimate(const NcVertex3D *vertices, int vertex_count,
                         const unsigned int *indices, int index_count, float factor)
{
    if (!nc.ready || !vertices || vertex_count <= 0 || !indices || index_count <= 0)
        return (NcMesh){0};
    if (!isfinite(factor) || index_count % 3 != 0)
        return (NcMesh){0};
    for (int i = 0; i < index_count; ++i)
        if (indices[i] >= (unsigned int)vertex_count)
            return (NcMesh){0};
    if (factor < 0.05f)
        factor = 0.05f;
    if (factor > 0.9f)
        factor = 0.9f;

    float cell = nc__lod_cell(vertices, vertex_count, factor);
    if (cell <= 0)
        return (NcMesh){0};

    // Map each source vertex to a weld cell, snap to the cell center, and
    // give it an output index on first sight.
    int *remap = malloc(sizeof(int) * (size_t)vertex_count);
    NcLodCell *cells = malloc(sizeof(NcLodCell) * (size_t)vertex_count);
    if (!remap || !cells)
    {
        free(remap);
        free(cells);
        return (NcMesh){0};
    }
    NcMeshBuilder b;
    nc__mesh_builder_init(&b);
    for (int i = 0; i < vertex_count; i++)
    {
        // Center the grid on the origin. Otherwise a flat coordinate at
        // zero shifts half a cell and opposite poles snap asymmetrically.
        NcLodCell c = {(int)roundf(vertices[i].x / cell),
                       (int)roundf(vertices[i].y / cell),
                       (int)roundf(vertices[i].z / cell)};
        cells[i] = c;
        int found = -1;
        for (int j = i - 1; j >= 0; j--) // linear weld scan; meshes here are small
        {
            if (nc__lod_cell_eq(cells[j], c))
            {
                found = remap[j];
                break;
            }
        }
        if (found < 0)
        {
            // Snap to the cell center: representative position.
            NcVertex3D v = vertices[i];
            v.x = c.x * cell;
            v.y = c.y * cell;
            v.z = c.z * cell;
            if (v.r == 0 && v.g == 0 && v.b == 0 && v.a == 0)
                v.r = v.g = v.b = v.a = 1.0f;
            nc__mesh_builder_vertex(&b, v);
            found = b.vertex_count - 1;
        }
        remap[i] = found;
    }

    // Re-index the triangles; degenerate (two indices welded together) drop.
    for (int t = 0; t + 2 < index_count; t += 3)
    {
        unsigned int a = remap[indices[t]];
        unsigned int bb = remap[indices[t + 1]];
        unsigned int c = remap[indices[t + 2]];
        if (a != bb && bb != c && a != c)
        {
            nc__mesh_builder_index(&b, a);
            nc__mesh_builder_index(&b, bb);
            nc__mesh_builder_index(&b, c);
        }
    }
    NcMesh mesh = nc__mesh_upload(&b);
    nc__mesh_builder_free(&b);
    free(remap);
    free(cells);
    return mesh;
}

NcMesh nc_lod_pick(NcMesh high, NcMesh low, NcCamera3D camera, NcVec3 center,
                   float near, float far)
{
    if (!nc.ready)
        return high;
    if (!isfinite(near) || !isfinite(far) || near >= far)
        return high;
    float dist = nc_vec3_length(nc_vec3_sub(camera.position, center));
    // Inside `near`: high detail. Beyond `far`: low. Between: pick by the
    // midpoint (a simple two-level rule without hysteresis).
    if (dist <= near)
        return high;
    if (dist >= far)
        return low;
    return dist - near < far - dist ? high : low;
}

// ---------------------------------------------------------------------------
// IQM (Inter-Quake Model) import, format version 2.
// Header, then text (joints + meshes), then arrays: vertex data in typed
// blocks (positions, normals, UVs, blend indices/weights), triangle
// indices. One NcModel mesh per IQM mesh; skinning data is read but the
// engine's skinned path is glTF-only, so IQM draws as a static model with
// the base pose.
// ---------------------------------------------------------------------------
typedef struct NcIqmHeader {
    char magic[16];          // "INTERQUAKEMODEL\0"
    unsigned int version;    // 2
    unsigned int filesize;
    unsigned int flags;
    unsigned int num_text, ofs_text;
    unsigned int num_meshes, ofs_meshes;
    unsigned int num_vertexarrays, num_vertexes, ofs_vertexarrays;
    unsigned int num_triangles, ofs_triangles;
    // Remaining v2 header fields aren't needed for static geometry.
} NcIqmHeader;

typedef struct NcIqmVertexArray {
    unsigned int type;   // 0 position, 1 texcoord, 2 normal, 3 tangent, ...
    unsigned int flags; // 0x200 flat float format
    unsigned int format; // 7 = float
    unsigned int size;   // components per vertex
    unsigned int offset; // bytes from file start
} NcIqmVertexArray;

typedef struct NcIqmMesh {
    unsigned int name;      // ofs into text
    unsigned int material;  // ofs into text
    unsigned int first_vertex, num_vertexes;
    unsigned int first_triangle, num_triangles;
} NcIqmMesh;

#define NC_IQM_POSITION 0
#define NC_IQM_TEXCOORD 1
#define NC_IQM_NORMAL 2

static bool nc__iqm_range(unsigned int bytes, unsigned int offset, unsigned int count, size_t stride)
{
    return stride && offset <= bytes && count <= (bytes - offset) / stride;
}

NcModel nc__load_iqm(const char *path)
{
    NcModel model = {0};
    if (!nc.ready || !path)
        return model;
    FILE *file = fopen(path, "rb");
    if (!file)
        return model;
    NcIqmHeader h = {0};
    if (fread(&h, sizeof h, 1, file) != 1)
    {
        fclose(file);
        return model;
    }
    // Older Nocturne files used a four-byte tag and reversed these two
    // fields. Real IQM v2 starts with the full 16-byte magic string.
    bool legacy = memcmp(h.magic, "IQM", 4) == 0;
    if (legacy)
    {
        unsigned char *bytes = (unsigned char *)&h;
        memmove(bytes + sizeof h.magic, bytes + 4, sizeof h - sizeof h.magic);
        unsigned int offset = h.num_vertexes;
        h.num_vertexes = h.ofs_vertexarrays;
        h.ofs_vertexarrays = offset;
    }
    if ((!legacy && memcmp(h.magic, "INTERQUAKEMODEL", 16) != 0) || h.version != 2 ||
        !h.num_meshes || !h.num_triangles || !h.num_vertexes || !h.num_vertexarrays ||
        h.num_meshes > INT_MAX || h.num_vertexes > INT_MAX || h.num_triangles > INT_MAX / 3 ||
        !nc__iqm_range(h.filesize, h.ofs_meshes, h.num_meshes, sizeof(NcIqmMesh)) ||
        !nc__iqm_range(h.filesize, h.ofs_vertexarrays, h.num_vertexarrays, sizeof(NcIqmVertexArray)) ||
        !nc__iqm_range(h.filesize, h.ofs_triangles, h.num_triangles, 3 * sizeof(unsigned int)))
    {
        fclose(file);
        return model;
    }
    unsigned char *data = malloc(h.filesize);
    if (!data || fseek(file, 0, SEEK_SET) != 0 ||
        fread(data, 1, h.filesize, file) != h.filesize)
    {
        free(data);
        fclose(file);
        return model;
    }
    fclose(file);

    // Collect the vertex arrays we consume: positions, UVs, normals.
    NcIqmVertexArray attrs[3] = {0};
    for (unsigned int i = 0; i < h.num_vertexarrays; i++)
    {
        NcIqmVertexArray a;
        memcpy(&a, data + h.ofs_vertexarrays + i * sizeof a, sizeof a);
        if (a.format != 7 || a.type > NC_IQM_NORMAL) // IQM_FLOAT
            continue;
        unsigned int components = a.type == NC_IQM_TEXCOORD ? 2 : 3;
        if (a.size >= components && a.size <= 4 &&
            nc__iqm_range(h.filesize, a.offset, h.num_vertexes, a.size * sizeof(float)))
            attrs[a.type] = a;
    }
    if (!attrs[NC_IQM_POSITION].size)
    {
        free(data);
        return model; // no position array: unusable
    }

    model.meshes = calloc(h.num_meshes, sizeof(NcMesh));
    if (!model.meshes)
    {
        free(data);
        return model;
    }
    model.mesh_count = (int)h.num_meshes;
    for (unsigned int m = 0; m < h.num_meshes; m++)
    {
        NcMeshBuilder b;
        nc__mesh_builder_init(&b);
        // The per-mesh ranges index into the file-wide arrays; a malformed
        // file can declare more than it contains and read past the buffer.
        // Clamp both ranges to what the header actually holds.
        NcIqmMesh part;
        memcpy(&part, data + h.ofs_meshes + m * sizeof part, sizeof part);
        unsigned int mesh_first_vertex = part.first_vertex;
        unsigned int mesh_num_vertexes = part.num_vertexes;
        if (mesh_first_vertex > h.num_vertexes)
            mesh_num_vertexes = 0;
        else if (mesh_num_vertexes > h.num_vertexes - mesh_first_vertex)
            mesh_num_vertexes = h.num_vertexes - mesh_first_vertex;
        unsigned int mesh_first_triangle = part.first_triangle;
        unsigned int mesh_num_triangles = part.num_triangles;
        if (mesh_first_triangle > h.num_triangles)
            mesh_num_triangles = 0;
        else if (mesh_num_triangles > h.num_triangles - mesh_first_triangle)
            mesh_num_triangles = h.num_triangles - mesh_first_triangle;
        for (unsigned int v = 0; v < mesh_num_vertexes; v++)
        {
            NcVertex3D vertex = {0};
            unsigned int index = mesh_first_vertex + v;
            // Legacy files can place the floats at unaligned byte offsets.
            float *dest[] = {&vertex.x, &vertex.u, &vertex.nx};
            for (int k = 0; k < 3; ++k)
            {
                NcIqmVertexArray a = attrs[k];
                if (a.size)
                    memcpy(dest[k], data + a.offset + (size_t)index * a.size * sizeof(float),
                           (k == NC_IQM_TEXCOORD ? 2 : 3) * sizeof(float));
            }
            vertex.r = vertex.g = vertex.b = vertex.a = 1.0f;
            nc__mesh_builder_vertex(&b, vertex);
        }
        for (unsigned int t = 0; t < mesh_num_triangles; t++)
        {
            unsigned int tri[3];
            memcpy(tri, data + h.ofs_triangles + (mesh_first_triangle + t) * sizeof tri, sizeof tri);
            for (int i = 0; i < 3; ++i)
                tri[i] -= mesh_first_vertex;
            if (tri[0] < mesh_num_vertexes && tri[1] < mesh_num_vertexes && tri[2] < mesh_num_vertexes)
                for (int i = 0; i < 3; ++i)
                    nc__mesh_builder_index(&b, tri[i]);
        }
        model.meshes[m] = nc__mesh_upload(&b);
        nc__mesh_builder_free(&b);
        if (!model.meshes[m].vbo)
        {
            nc_unload_model(model);
            free(data);
            return (NcModel){0};
        }
    }
    free(data);
    return nc__model_mint_token(model);
}

NcModel nc__load_obj_model(const char *path)
{
    return nc__parse_obj(path, true);
}

NcMesh nc_load_mesh_from_obj(const char *path)
{
    NcModel model = nc__parse_obj(path, false);
    if (!model.mesh_count)
        return (NcMesh){0};
    NcMesh mesh = model.meshes[0];
    free(model.meshes);
    return mesh;
}
