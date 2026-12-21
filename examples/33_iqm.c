/*
    33_iqm.c - IQM (Inter-Quake Model) import smoke.

    Loads examples/assets/test.iqm (two meshes in one file: a tetrahedron
    and a plate), draws both rotating with a point light, and shows the
    mesh/vertex/index counts. IQM v2 vertex arrays (position, texcoord,
    normal) map onto NcVertex3D; the engine reads skins but draws IQM in
    the base pose (skinned playback is glTF-only). ESC quits.
*/

#include "nocturne.h"
#include "example_assets.h"

#include <math.h>
#include <stdio.h>

int main(EXAMPLE_ARGS)
{
    if (!nc_open_window(800, 520, "Nocturne: IQM import"))
        return 1;
    nc_set_target_fps(60);

    NcModel model = nc_load_model(EXAMPLE_ASSET("test.iqm"));
    if (model.mesh_count != 2)
    {
        fprintf(stderr, "Expected two meshes from examples/assets/test.iqm\n");
        nc_unload_model(model);
        nc_close_window();
        return 1;
    }
    int verts = 0, indices = 0;
    for (int i = 0; i < model.mesh_count; i++)
    {
        verts += model.meshes[i].vertex_count;
        indices += model.meshes[i].index_count;
    }
    printf("iqm loaded: %d meshes, %d vertices, %d indices\n",
           model.mesh_count, verts, indices);

    NcLight lamp = nc_make_point_light(nc_vec3(3, 3, 3), NC_COLOR(255, 240, 200, 255), 12.0f);
    nc_set_light(0, nc_make_directional_light(nc_vec3(-0.5f, -1, -0.3f), NC_WHITE));
    nc_set_light(1, lamp);
    NcCamera3D camera;
    camera.position = nc_vec3(2.5f, 4.5f, 6.0f);
    camera.target = nc_vec3(0, 0, 0);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 45;
    camera.projection = NC_CAMERA_PERSPECTIVE;

    float spin = 0;
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        spin = fmodf(spin + nc_get_frame_time() * 35, 360);
        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(50, 50, 60, 255));
        nc_draw_model_ex(model, nc_vec3(0, 0.15f, 0), nc_vec3(0, spin, 0),
                         1, NC_SKYBLUE);
        nc_draw_grid(8, 1.0f);
        nc_end_mode3d();

        nc_draw_text(20, 20, NC_WHITE, "IQM: %d meshes, %d verts, %d indices",
                     model.mesh_count, verts, indices);
        nc_draw_text(20, 44, NC_LIME, "tetra + plate in one file; ESC quits");
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    nc_unload_model(model);
    nc_close_window();
    return 0;
}
