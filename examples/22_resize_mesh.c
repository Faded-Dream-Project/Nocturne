/*
    22_resize_mesh.c - resizable mesh updates.

    Builds one triangle, then grows the mesh through 3, 6, 12 ... 96
    vertices each frame on the SAME handle: the GPU buffers grow
    geometrically and are reused whenever the new data fits. The stats
    readout shows the draw call count stays 1. SPACE pauses, ESC quits.
*/

#include "nocturne.h"

#include <math.h>
#include <stdio.h>

static void ring_vertex(NcVertex3D *v, int i, int total)
{
    // Spiral band: radius grows with i so bounds visibly change.
    float a = (float)i * 2.399963f;               // golden-angle phyllotaxis
    float r = 0.2f + 0.9f * (float)i / (float)total;
    v->x = r * cosf(a);
    v->y = (float)i * 0.02f;
    v->z = r * sinf(a);
    v->nx = 0.0f; v->ny = 1.0f; v->nz = 0.0f;
    v->u = v->x * 0.5f + 0.5f; v->v = v->z * 0.5f + 0.5f;
    v->r = 0.1f + (float)i / total * 0.6f;
    v->g = 0.8f;
    v->b = 0.7f;
    v->a = 1.0f;
}

int main(void)
{
    if (!nc_open_window(760, 480, "Nocturne: resize mesh"))
        return 1;
    nc_set_target_fps(60);

    enum { CAP = 96 };
    static NcVertex3D vertices[CAP];
    static unsigned int indices[(CAP - 2) * 3];

    NcMesh mesh = {0}; // grown into existence by the first resize
    int count = 3;     // 3, 6, ... up to CAP vertices per loop
    bool paused = false;

    NcCamera3D camera;
    camera.position = nc_vec3(0, 3.0f, 5.0f);
    camera.target = nc_vec3(0, 0.6f, 0);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 50;
    camera.projection = NC_CAMERA_PERSPECTIVE;

    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        if (nc_key_pressed(NC_KEY_SPACE))
            paused = !paused;
        if (!paused)
            count = count + 3 > CAP ? 3 : count + 3;

        // Rebuild the fan: `count` vertices, count-2 triangles.
        for (int i = 0; i < count; i++)
            ring_vertex(&vertices[i], i, count);
        for (int t = 0; t + 2 < count; t++)
        {
            indices[t * 3 + 0] = 0;
            indices[t * 3 + 1] = (unsigned int)t + 1;
            indices[t * 3 + 2] = (unsigned int)t + 2;
        }
        if (count >= 3 && !nc_resize_mesh(&mesh, vertices, count, indices, (count - 2) * 3))
        {
            printf("resize failed at %d vertices\n", count);
            break;
        }

        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(255, 255, 255, 255));
        nc_draw_mesh(mesh, nc_mat4_identity(), (NcTexture){0}, NC_WHITE);
        nc_draw_grid(10, 1.0f);
        nc_end_mode3d();

        NcRenderStats stats = nc_get_render_stats();
        nc_draw_text(24, 24, NC_WHITE, "%d vertices / %d triangles",
                     count, count - 2);
        nc_draw_text(24, 48, NC_SKYBLUE, "bounds Y max %.2f   draw calls %d",
                     mesh.bounds.max.y, stats.draw_calls);
        nc_draw_text(24, 72, NC_LIME, "SPACE pause - ESC quit");
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    nc_unload_mesh(mesh);
    nc_close_window();
    return 0;
}
