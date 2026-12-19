/*
    23_many_meshes.c - the many-mesh scene path.

    5000 cubes spread over a field. nc_draw_scene culls against the camera
    frustum, buckets by mesh/texture/tint and submits the survivors; the
    stats overlay shows submitted vs total and the draw-call count. Mouse
    look + WASD to move, SPACE toggles culling, ESC quits. The atlas half
    draws 1000 quads from one 2x2 atlas through nc_draw_scene_atlas.
*/

#include "nocturne.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

enum { COUNT = 5000, ATLAS_COUNT = 1000 };

int main(void)
{
    if (!nc_open_window(1024, 640, "Nocturne: many meshes"))
        return 1;
    nc_set_target_fps(60);

    // One unit cube shared by all scene entries.
    NcMesh cube = nc_gen_mesh_cube();

    // One atlas mesh: a quad with CPU-side vertices for the atlas path.
    NcAtlasMesh quad;
    NcVertex3D qv[4] = {
        {-0.5f, 0, -0.5f, 0, 1, 0, 0, 0, 1, 1, 1, 1},
        { 0.5f, 0, -0.5f, 0, 1, 0, 1, 0, 1, 1, 1, 1},
        { 0.5f, 0,  0.5f, 0, 1, 0, 1, 1, 1, 1, 1, 1},
        {-0.5f, 0,  0.5f, 0, 1, 0, 0, 1, 1, 1, 1, 1}
    };
    unsigned int qi[6] = {0, 1, 2, 0, 2, 3};
    quad.vertices = qv;
    quad.vertex_count = 4;
    quad.indices = qi;
    quad.index_count = 6;
    quad.bounds.min = nc_vec3(-0.5f, 0, -0.5f);
    quad.bounds.max = nc_vec3(0.5f, 0, 0.5f);

    // A 2x2 atlas of four colors.
    NcColor cells[4] = { NC_ORANGE, NC_SKYBLUE, NC_LIME, NC_VIOLET };
    NcColor pixels[8 * 8];
    for (int c = 0; c < 4; c++)
        // each cell is 4x4 in an 8x8 image
        for (int y = 0; y < 4; y++)
            for (int x = 0; x < 4; x++)
            {
                int row = (c / 2) * 4 + y, col = (c % 2) * 4 + x;
                pixels[row * 8 + col] = cells[c];
            }
    NcImage atlas_img = { 8, 8, 4, pixels };
    NcTexture atlas = nc_load_texture_from_image(atlas_img);
    nc_set_texture_filter(atlas, NC_FILTER_POINT);

    // 5000 scene entries in a spiral field.
    NcMeshDraw *entries = malloc((size_t)COUNT * sizeof(*entries));
    NcAtlasDraw *atlas_entries = malloc((size_t)ATLAS_COUNT * sizeof(*atlas_entries));
    if (!entries || !atlas_entries)
        return 1;
    NcColor palette[3] = { NC_LIME, NC_SKYBLUE, NC_ORANGE };
    for (int i = 0; i < COUNT; i++)
    {
        float a = (float)i * 2.399963f;
        float r = 1.5f + sqrtf((float)i) * 0.55f;
        entries[i].mesh = cube;
        entries[i].transform = nc_mat4_translate(r * cosf(a), 0.35f, r * sinf(a));
        entries[i].texture = (NcTexture){0};
        entries[i].tint = palette[i % 3];
        entries[i].bounds_center = nc_vec3(0, 0, 0);
        entries[i].bounds_radius = 0.0f;
    }
    for (int i = 0; i < ATLAS_COUNT; i++)
    {
        atlas_entries[i].mesh = quad;
        atlas_entries[i].transform = nc_mat4_translate((float)(i % 50) - 24.5f, 1.2f,
                                                       (float)(i / 50) - 9.5f);
        atlas_entries[i].texture = atlas;
        int cell = i % 4;
        atlas_entries[i].tile.u0 = (cell % 2) * 0.5f;
        atlas_entries[i].tile.v0 = (cell / 2) * 0.5f;
        atlas_entries[i].tile.u1 = atlas_entries[i].tile.u0 + 0.5f;
        atlas_entries[i].tile.v1 = atlas_entries[i].tile.v0 + 0.5f;
        atlas_entries[i].tint = NC_WHITE;
    }

    NcCamera3D camera;
    camera.position = nc_vec3(0, 6.0f, 22.0f);
    camera.target = nc_vec3(0, 0.5f, 0);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 55;
    camera.projection = NC_CAMERA_PERSPECTIVE;

    bool culling = true;
    double yaw = 0.0, pitch = -0.15;
    while (!nc_window_should_close())
    {
        nc_begin_drawing();

        // Fly-around camera: arrows + Q/E for height.
        yaw += (nc_key_down(NC_KEY_RIGHT) ? 0.03f : 0) - (nc_key_down(NC_KEY_LEFT) ? 0.03f : 0);
        pitch += (nc_key_down(NC_KEY_DOWN) ? 0.02f : 0) - (nc_key_down(NC_KEY_UP) ? 0.02f : 0);
        float height = 6.0f + ((nc_key_down(NC_KEY_E) ? 1 : 0) - (nc_key_down(NC_KEY_Q) ? 1 : 0)) * 0.1f;
        if (nc_key_pressed(NC_KEY_SPACE))
            culling = !culling;
        pitch = nc_clamp(pitch, -1.4f, 1.4f);
        camera.position = nc_vec3(0, height, 24.0f);
        float dx = 24.0f * cosf(pitch) * sinf(yaw), dz = 24.0f * cosf(pitch) * cosf(yaw);
        camera.position = nc_vec3(-dx, height, -dz);
        camera.target = nc_vec3(0, 0.5f, 0);

        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(255, 255, 255, 255));
        int submitted = nc_draw_scene(entries, COUNT, culling ? 120.0f : 0.0f);
        int atlas_submitted = nc_draw_scene_atlas(atlas_entries, ATLAS_COUNT, culling ? 120.0f : 0.0f);
        nc_draw_grid(20, 2.0f);
        nc_end_mode3d();

        NcRenderStats stats = nc_get_render_stats();
        nc_draw_text(20, 20, NC_WHITE, "scene: %d / %d meshes submitted",
                     submitted, COUNT);
        nc_draw_text(20, 44, NC_SKYBLUE, "atlas: %d / %d quads, 1 texture",
                     atlas_submitted, ATLAS_COUNT);
        nc_draw_text(20, 68, NC_LIME, "draw calls %d   triangles %d",
                     stats.draw_calls, stats.triangles);
        nc_draw_text(20, 92, NC_ORANGE, "SPACE culling: %s - arrows/Q/E camera - ESC quit",
                     culling ? "on" : "off");
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    free(entries);
    free(atlas_entries);
    nc_unload_mesh(cube);
    nc_unload_texture(atlas);
    nc_close_window();
    return 0;
}
