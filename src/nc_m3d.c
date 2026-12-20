// Model 3D triangle import. The SDK owns the decoded data until upload.
#include "nc_internal.h"
#include <stdlib.h>
#include <limits.h>
#include <math.h>
#include "../third_party/m3d/import.h"

NcModel nc__load_m3d(const char *path)
{
    NcModel out = {0};
    int bytes = 0;
    unsigned char *data = nc__read_file(path, &bytes);
    if (!data || bytes < 12)
        goto done;
    if (!memcmp(data, "3DMO", 4))
    {
        unsigned n = data[4] | data[5] << 8 | data[6] << 16 | (unsigned)data[7] << 24;
        if (n != (unsigned)bytes)
            goto done;
    }
    else if (memcmp(data, "3dmo", 4))
        goto done;
    unsigned char *padded = realloc(data, (size_t)bytes + 32);
    if (!padded)
        goto done;
    data = padded;
    memset(data + bytes, 0, 32);
    m3d_t *m = m3d_load(data, NULL, NULL, NULL);
    if (!m)
        goto done;
    if (M3D_ERR_ISFATAL(m->errcode) || !m->face || !m->vertex || !m->numface ||
        m->numface > INT_MAX / (3 * sizeof(NcVertex3D)))
        goto release;
    int count = (int)m->numface * 3;
    NcVertex3D *vertices = calloc((size_t)count, sizeof(*vertices));
    unsigned *indices = calloc((size_t)count, sizeof(*indices));
    bool missing = false;
    if (!vertices || !indices)
        goto cleanup;
    for (int i = 0; i < count; i++)
    {
        const m3df_t *f = &m->face[i / 3];
        int j = i % 3;
        if (f->vertex[j] >= m->numvertex)
            goto cleanup;
        const m3dv_t *v = &m->vertex[f->vertex[j]];
        NcVertex3D *d = &vertices[i];
        d->x = v->x * m->scale;
        d->y = v->y * m->scale;
        d->z = v->z * m->scale;
        unsigned c = v->color ? v->color : 0xffffffffu;
        d->r = (c & 255) / 255.f;
        d->g = ((c >> 8) & 255) / 255.f;
        d->b = ((c >> 16) & 255) / 255.f;
        d->a = (c >> 24) / 255.f;
        if (f->texcoord[j] < m->numtmap)
        {
            d->u = m->tmap[f->texcoord[j]].u;
            d->v = 1 - m->tmap[f->texcoord[j]].v;
        }
        if (f->normal[j] < m->numvertex)
        {
            const m3dv_t *n = &m->vertex[f->normal[j]];
            d->nx = n->x;
            d->ny = n->y;
            d->nz = n->z;
        }
        else
            missing = true;
        indices[i] = (unsigned)i;
    }
    if (missing)
        nc_generate_normals(vertices, count, indices, count);
    out.meshes = calloc(1, sizeof(NcMesh));
    if (out.meshes)
    {
        *out.meshes = nc_upload_mesh(vertices, count, indices, count);
        if (out.meshes->vbo)
            out.mesh_count = 1;
        else
        {
            free(out.meshes);
            out.meshes = NULL;
        }
    }
cleanup:
    free(indices);
    free(vertices);
release:
    m3d_free(m);
done:
    free(data);
    return nc__model_mint_token(out);
}
