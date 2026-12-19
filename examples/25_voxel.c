/*
    25_voxel.c - voxel helpers: DDA raycast and AABB sweep.

    A tiny solid grid (a checkerboard floor plus a wall) is drawn with the
    instanced cube path. The mouse ray is cast through the grid with
    nc_ray_voxel; the hit cell highlights and the hit printout shows cell,
    normal and distance. A swept box (WASD to move) resolves against the
    same grid with nc_sweep_aabb, sliding along walls. ESC quits.
*/

#include "nocturne.h"

#include <stdio.h>

#define G 16 // grid cells per side

typedef struct NcGrid {
    unsigned char cells[G * 6 * G]; // y layers 0..5, x z per layer
} NcGrid;

static bool grid_solid(int x, int y, int z, void *user)
{
    NcGrid *grid = (NcGrid *)user;
    if (x < 0 || x >= G || z < 0 || z >= G || y < 0 || y >= 6)
        return false;
    return grid->cells[(y * G + z) * G + x] != 0;
}

int main(void)
{
    if (!nc_open_window(900, 560, "Nocturne: voxel helpers"))
        return 1;
    nc_set_target_fps(60);

    NcGrid grid = {0};
    for (int x = 0; x < G; x++)
        for (int z = 0; z < G; z++)
        {
            grid.cells[(0 * G + z) * G + x] = 1;              // floor
            if ((x + z) % 2 == 0)
                grid.cells[(1 * G + z) * G + x] = 1;          // checker
            if (x == 3 && z < 10)
                grid.cells[((z % 3) * G + z) * G + x] = 1;    // stepped wall
        }

    NcMesh cube = nc_gen_mesh_cube();

    NcCamera3D camera;
    camera.position = nc_vec3(8, 8.0f, 14.0f);
    camera.target = nc_vec3(8, 0.5f, 4.0f);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 55;
    camera.projection = NC_CAMERA_PERSPECTIVE;

    // The swept player box.
    NcBounds3 player = { { 6.7f, 1.05f, 2.7f }, { 7.3f, 1.95f, 3.3f } };

    while (!nc_window_should_close())
    {
        nc_begin_drawing();

        // WASD movement resolved against the grid.
        NcVec3 delta = {0, 0, 0};
        if (nc_key_down(NC_KEY_W)) delta.z -= 0.12f;
        if (nc_key_down(NC_KEY_S)) delta.z += 0.12f;
        if (nc_key_down(NC_KEY_A)) delta.x -= 0.12f;
        if (nc_key_down(NC_KEY_D)) delta.x += 0.12f;
        NcSweepResult moved = nc_sweep_aabb(player, delta, grid_solid, &grid);
        player = moved.box;

        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(255, 255, 255, 255));

        // Draw all solid cells with one instancing-friendly path.
        static NcMeshDraw cells[G * 6 * G];
        int count = 0;
        for (int y = 0; y < 6; y++)
            for (int z = 0; z < G; z++)
                for (int x = 0; x < G; x++)
                    if (grid.cells[(y * G + z) * G + x])
                    {
                        cells[count].mesh = cube;
                        cells[count].transform = nc_mat4_translate((float)x + 0.5f,
                                                                   (float)y + 0.5f,
                                                                   (float)z + 0.5f);
                        cells[count].texture = (NcTexture){0};
                        cells[count].tint = y == 0 ? NC_MAROON
                                        : (y == 1 ? NC_LIME : NC_SKYBLUE);
                        cells[count].bounds_center = nc_vec3(0, 0, 0);
                        cells[count].bounds_radius = 0.0f;
                        count++;
                    }

        // Ray from the camera through the screen center into the grid.
        NcVec3 dir = nc_vec3_sub(camera.target, camera.position);
        dir = nc_vec3_normalize(dir);
        NcRayHit hit = nc_ray_voxel(camera.position, dir, 40.0f, grid_solid, &grid);
        if (hit.hit && hit.cell.y >= 0)
        {
            // Highlight the hit cell.
            cells[count].mesh = cube;
            cells[count].transform = nc_mat4_translate((float)hit.cell.x + 0.5f,
                                                       (float)hit.cell.y + 0.5f,
                                                       (float)hit.cell.z + 0.5f);
            cells[count].texture = (NcTexture){0};
            cells[count].tint = NC_ORANGE;
            cells[count].bounds_center = nc_vec3(0, 0, 0);
            cells[count].bounds_radius = 0.0f;
            count++;
        }
        nc_draw_scene(cells, count, 0.0f);

        // The swept player box as a wireframe-ish overlay cube.
        NcColor pcol = moved.hit_x || moved.hit_z ? NC_ORANGE : NC_VIOLET;
        NcVec3 pc = nc_vec3_scale(nc_vec3_add(player.min, player.max), 0.5f);
        nc_draw_cube(pc, nc_vec3_sub(player.max, player.min), pcol);

        nc_end_mode3d();

        nc_draw_text(20, 20, NC_WHITE, "hit %s", hit.hit ? "yes" : "no");
        if (hit.hit)
            nc_draw_text(20, 44, NC_SKYBLUE, "cell (%d, %d, %d)  dist %.2f",
                         hit.cell.x, hit.cell.y, hit.cell.z, hit.distance);
        nc_draw_text(20, 68, NC_LIME, "normal (%.0f, %.0f, %.0f)",
                     hit.normal.x, hit.normal.y, hit.normal.z);
        bool blocked = moved.hit_x || moved.hit_z;
        nc_draw_text(20, 92, NC_ORANGE, "player blocked: %s",
                     blocked ? "yes (wall)" : "no");
        nc_draw_text(20, 116, NC_VIOLET, "WASD move - ESC quit");
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    nc_unload_mesh(cube);
    nc_close_window();
    return 0;
}
