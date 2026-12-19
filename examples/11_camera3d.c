/*
    11_camera3d.c - a 3D camera orbiting a small scene.

    Arrows rotate the camera around the scene, wheel zooms, W/S moves the
    camera height. Shows cubes, spheres, cylinders, a plane and the grid.
*/

#include "nocturne.h"

#include <math.h>

int main(void)
{
    nc_open_window(800, 450, "Nocturne: camera3d");
    nc_set_target_fps(60);

    // A continuous vertical gradient on the sides meets solid poles.
    NcImage faces[6];
    for (int i = 0; i < 6; i++)
    {
        faces[i] = nc_gen_image_color(64, 64, i == 2 ? NC_DARKBLUE : NC_SKYBLUE);
        if (i == 2 || i == 3)
            continue;
        for (int y = 0; y < 64; y++)
        {
            NcColor row = NC_COLOR(102 * y / 63, 82 + 109 * y / 63, 172 + 83 * y / 63, 255);
            for (int x = 0; x < 64; x++)
                nc_image_draw_pixel(&faces[i], x, y, row);
        }
    }
    NcCubemap sky = nc_load_cubemap(faces);
    for (int i = 0; i < 6; i++)
        nc_unload_image(faces[i]);

    NcMesh post = nc_gen_mesh_cube();
    NcMat4 posts[32];
    for (int i = 0; i < 32; i++)
    {
        float a = i * (6.2831853f / 32);
        NcMat4 position = nc_mat4_translate(5 * cosf(a), 0.3f, 5 * sinf(a));
        posts[i] = nc_mat4_multiply(position, nc_mat4_scale(0.18f, 0.6f, 0.18f));
    }

    float yaw = 45.0f;    // camera orbit angle
    float pitch = 30.0f;  // height angle
    float distance = 12.0f;

    while (!nc_window_should_close())
    {
        float dt = nc_get_frame_time();
        if (nc_key_down(NC_KEY_RIGHT))
            yaw += 60.0f * dt;
        if (nc_key_down(NC_KEY_LEFT))
            yaw -= 60.0f * dt;
        if (nc_key_down(NC_KEY_UP))
            pitch += 40.0f * dt;
        if (nc_key_down(NC_KEY_DOWN))
            pitch -= 40.0f * dt;
        if (pitch < 5.0f)
            pitch = 5.0f;
        if (pitch > 85.0f)
            pitch = 85.0f;
        distance = nc_clamp(distance - nc_get_mouse_wheel(), 4.0f, 30.0f);

        NcCamera3D cam;
        float yr = yaw * (3.14159265f / 180.0f);
        float pr = pitch * (3.14159265f / 180.0f);
        cam.position = (NcVec3){ distance * cosf(pr) * sinf(yr),
                                 distance * sinf(pr),
                                 distance * cosf(pr) * cosf(yr) };
        cam.target = (NcVec3){ 0.0f, 0.5f, 0.0f };
        cam.up = (NcVec3){ 0.0f, 1.0f, 0.0f };
        cam.fov_y = 60.0f;
        cam.projection = NC_CAMERA_PERSPECTIVE;

        nc_begin_drawing();
        nc_clear(NC_SKYBLUE);
        nc_draw_skybox(sky, cam);

        nc_begin_mode3d(cam);
        nc_draw_grid(20, 1.0f);

        nc_draw_mesh_instanced(post, (NcTexture){0}, posts, 32, NC_DARKGRAY);

        // A little sculpture garden.
        nc_draw_cube((NcVec3){ 0.0f, 0.75f, 0.0f }, (NcVec3){ 1.5f, 1.5f, 1.5f }, NC_MAROON);
        nc_draw_sphere((NcVec3){ 2.5f, 0.6f, 1.0f }, 0.6f, NC_LIME);
        nc_draw_cylinder((NcVec3){ -2.5f, 0.9f, 1.0f }, 0.5f, 1.8f, NC_VIOLET);
        nc_draw_plane((NcVec3){ 0.0f, 0.0f, 0.0f }, (NcVec2){ 4.0f, 4.0f }, NC_BEIGE);
        nc_draw_line3d((NcVec3){ -2.0f, 3.0f, -2.0f }, (NcVec3){ 2.0f, 0.0f, 2.0f }, 0.04f, NC_ORANGE);
        nc_end_mode3d();

        nc_draw_text(10, 5, NC_WHITE, "camera3d: arrows = orbit, wheel = zoom - %d fps",
                     nc_get_fps());
        nc_draw_text(10, 25, NC_WHITE, "cam (%.1f, %.1f, %.1f)",
                     cam.position.x, cam.position.y, cam.position.z);
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_unload_cubemap(sky);
    nc_unload_mesh(post);
    nc_close_window();
    return 0;
}
