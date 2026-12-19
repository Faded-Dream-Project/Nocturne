/*
    14_model.c - loading and drawing a 3D model.

    Writes a small pyramid .obj plus a .png texture at startup, loads them
    back as a model, and spins it. Pass your own .obj path as the first
    argument to load a real model (put a .png with the same base name next
    to it for a material).
*/

#include "nocturne.h"
#include "temp_file.h"

#include <stdio.h>

static void write_pyramid(const char *path)
{
    FILE *f = fopen(path, "w");
    if (f == NULL)
        return;
    fprintf(f,
            "# nocturne example pyramid\n"
            "v 0.0 1.2 0.0\n"
            "v -1.0 -0.8 1.0\n"
            "v 1.0 -0.8 1.0\n"
            "v 1.0 -0.8 -1.0\n"
            "v -1.0 -0.8 -1.0\n"
            "vt 0.5 1.0\n"
            "vt 0.0 0.0\n"
            "vt 1.0 0.0\n"
            "vn 0.0 0.9 0.0\n"
            "vn -0.6 0.0 0.8\n"
            "vn 0.6 0.0 0.8\n"
            "vn 0.6 0.0 -0.8\n"
            "vn -0.6 0.0 -0.8\n"
            "f 1/1/1 2/2/2 3/3/3\n"
            "f 1/1/1 3/3/3 4/3/4\n"
            "f 1/1/1 4/3/4 5/2/5\n"
            "f 1/1/1 5/2/5 2/2/2\n");
    fclose(f);
}

int main(int argc, char **argv)
{
    nc_open_window(800, 450, "Nocturne: model");
    nc_set_target_fps(60);

    // Fixture pyramid (or a user-supplied model).
#ifdef _WIN32
    char pyramid[MAX_PATH];
    if (argc <= 1 && !temp_file(pyramid))
    {
        nc_close_window();
        return 1;
    }
    const char *obj = pyramid;
#else
    const char *obj = "/tmp/nocturne_pyramid.obj";
#endif
    if (argc > 1)
        obj = argv[1];
    else
        write_pyramid(obj);

    NcModel model = nc_load_model(obj);
    if (argc <= 1)
        remove(obj);
    if (model.mesh_count == 0)
    {
        printf("could not load %s\n", obj);
        nc_close_window();
        return 1;
    }

    NcCamera3D cam;
    cam.position = (NcVec3){ 4.0f, 3.0f, 5.0f };
    cam.target = (NcVec3){ 0.0f, 0.0f, 0.0f };
    cam.up = (NcVec3){ 0.0f, 1.0f, 0.0f };
    cam.fov_y = 55.0f;
    cam.projection = NC_CAMERA_PERSPECTIVE;

    float spin = 0.0f;
    while (!nc_window_should_close())
    {
        spin += 60.0f * nc_get_frame_time();

        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);

        nc_begin_mode3d(cam);
        nc_draw_grid(12, 1.0f);
        nc_draw_model_ex(model, (NcVec3){ 0.0f, 0.0f, 0.0f },
                         (NcVec3){ 0.0f, spin, 0.0f }, 1.5f, NC_WHITE);
        nc_end_mode3d();

        nc_draw_text(10, 5, NC_WHITE, "model: %s - %d fps",
                     model.material.id != 0 ? "textured" : "untextured", nc_get_fps());
        nc_draw_text(10, 25, NC_WHITE, "%d mesh(es), %d vertices",
                     model.mesh_count, model.meshes[0].vertex_count);
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_unload_model(model);
    nc_close_window();
    return 0;
}
