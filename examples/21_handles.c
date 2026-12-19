/*
    21_handles.c - generation-counter resource handles.

    Loads the pyramid fixture model, unloads it, then calls every unload and
    draw again with the stale handle: each one logs a warning and does
    nothing instead of dereferencing freed memory. Prints what happened at
    each step. The same stunt runs for a mesh and a texture.
*/

#include "nocturne.h"

#include <stdio.h>

static int stale_events = 0;

static void step(const char *what)
{
    printf("  %s\n", what);
}

int main(void)
{
    if (!nc_open_window(400, 300, "Nocturne: handles"))
        return 1;
    nc_set_target_fps(0);
    nc_set_log_level(NC_LOG_INFO); // warnings below are the point

    printf("== generation-counter handles ==\n");

    // Model: load -> unload -> stale unload + stale draw.
    NcModel model = nc_load_model("examples/assets/pyramid.obj");
    step(model.mesh_count == 2 ? "model loaded (2 material groups)" : "model FAILED to load");
    nc_unload_model(model);
    step("model unloaded");
    nc_unload_model(model);
    stale_events++;
    nc_draw_model(model, nc_vec3(0, 0, 0), 1, NC_WHITE);
    stale_events++;
    step("stale unload + stale draw logged warnings, no crash");

    // Mesh: same lifetime stunt.
    NcVertex3D v[3] = { {0,0,0, 0,1,0, 0,0, 1,1,1,1},
                        {1,0,0, 0,1,0, 1,0, 1,1,1,1},
                        {0,0,1, 0,1,0, 0,1, 1,1,1,1} };
    unsigned int idx[3] = {0, 1, 2};
    NcMesh mesh = nc_upload_mesh(v, 3, idx, 3);
    step(mesh.vbo != 0 ? "mesh uploaded" : "mesh upload FAILED");
    nc_unload_mesh(mesh);
    step("mesh unloaded");
    nc_unload_mesh(mesh);
    stale_events++;
    step("stale mesh unload logged a warning");
    mesh.vbo = mesh.vbo; // keep the dead id visible for the draw attempt
    nc_draw_mesh(mesh, nc_mat4_identity(), (NcTexture){0}, NC_WHITE);
    stale_events++;
    step("stale mesh draw logged a warning");

    // Texture: load from an image, unload twice.
    NcImage img = nc_gen_image_color(8, 8, NC_RED);
    NcTexture tex = nc_load_texture_from_image(img);
    nc_unload_image(img);
    step(tex.id != 0 ? "texture uploaded" : "texture upload FAILED");
    nc_unload_texture(tex);
    step("texture unloaded");
    nc_unload_texture(tex);
    stale_events++;
    step("stale texture unload logged a warning");

    // One frame so the window is actually presented once.
    nc_begin_drawing();
    nc_clear(NC_NOCTURNE);
    nc_draw_text(24, 24, NC_WHITE, "%d stale-handle events survived", stale_events);
    nc_end_drawing();

    nc_close_window();
    printf("done: %d stale-handle events, all no-ops\n", stale_events);
    return 0;
}
