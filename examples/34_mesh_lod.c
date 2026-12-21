/*
    34_mesh_lod.c - mesh level-of-detail generation and selection.

    A high-detail sphere decimates into two lower levels with
    nc_mesh_decimate; LEFT/RIGHT move the camera and nc_lod_pick switches
    between levels by distance. The readout prints vertex counts of each
    level and which is active. The decimation is grid clustering: cells
    sized by the bounds times the factor, vertices snap to cell centers,
    duplicates weld and degenerate triangles drop.
*/

#include "nocturne.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

int main(void)
{
    if (!nc_open_window(800, 520, "Nocturne: mesh LOD"))
        return 1;
    nc_set_target_fps(60);

    // Upload and decimate the same source sphere: two triangles per quad.
    int rings = 48, sides = 48;
    int count = (rings + 1) * (sides + 1);
    NcVertex3D *v = malloc(sizeof(NcVertex3D) * (size_t)count);
    unsigned int *idx = malloc(sizeof(unsigned int) * (size_t)(rings * sides * 6));
    if (!v || !idx)
    {
        free(v);
        free(idx);
        nc_close_window();
        return 1;
    }
    int vi = 0;
    for (int r = 0; r <= rings; r++)
    {
        float phi = 3.14159265f * r / rings;
        for (int s = 0; s <= sides; s++)
        {
            float theta = 2 * 3.14159265f * s / sides;
            v[vi].x = sinf(phi) * cosf(theta);
            v[vi].y = cosf(phi);
            v[vi].z = sinf(phi) * sinf(theta);
            v[vi].nx = v[vi].x; v[vi].ny = v[vi].y; v[vi].nz = v[vi].z;
            v[vi].u = (float)s / sides; v[vi].v = (float)r / rings;
            v[vi].r = v[vi].g = v[vi].b = v[vi].a = 1.0f;
            vi++;
        }
    }
    int ii = 0;
    for (int r = 0; r < rings; r++)
        for (int s = 0; s < sides; s++)
        {
            int a = r * (sides + 1) + s, b2 = a + 1, c = a + sides + 1, d2 = c + 1;
            idx[ii++] = a; idx[ii++] = b2; idx[ii++] = d2;
            idx[ii++] = a; idx[ii++] = d2; idx[ii++] = c;
        }

    NcMesh high = nc_upload_mesh(v, vi, idx, ii);
    NcMesh mid = nc_mesh_decimate(v, vi, idx, ii, 0.1f);
    NcMesh low = nc_mesh_decimate(v, vi, idx, ii, 0.25f);
    free(v);
    free(idx);
    printf("lod levels: high %d verts, mid %d, low %d\n",
           high.vertex_count, mid.vertex_count, low.vertex_count);

    NcCamera3D camera;
    camera.position = nc_vec3(0, 2, 6);
    camera.target = nc_vec3(0, 1, 0);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 45;
    camera.projection = NC_CAMERA_PERSPECTIVE;

    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        float direction = nc_key_down(NC_KEY_RIGHT) - nc_key_down(NC_KEY_LEFT);
        camera.position.z = nc_clamp(camera.position.z + direction * 8 * nc_get_frame_time(), 3, 26);

        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(90, 90, 110, 255));
        // Each pick has two choices. Chain two pairs for transitions at
        // 8 and 18 world units, rather than skipping the middle mesh.
        NcMesh distant = nc_lod_pick(mid, low, camera, camera.target, 17, 19);
        NcMesh picked = nc_lod_pick(high, distant, camera, camera.target, 7, 9);
        nc_draw_mesh(picked, nc_mat4_translate(0, 1, 0), (NcTexture){0}, NC_WHITE);
        nc_draw_grid(10, 1.0f);
        nc_end_mode3d();

        const char *level = picked.vertex_count == high.vertex_count ? "high" :
                           picked.vertex_count == low.vertex_count ? "low" : "mid";
        nc_draw_text(20, 20, NC_WHITE, "level: %s (%d verts)  LEFT/RIGHT camera",
                     level, picked.vertex_count);
        nc_draw_text(20, 44, NC_LIME, "high %d | mid %d | low %d verts",
                     high.vertex_count, mid.vertex_count, low.vertex_count);
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    nc_unload_mesh(high);
    nc_unload_mesh(mid);
    nc_unload_mesh(low);
    nc_close_window();
    return 0;
}
