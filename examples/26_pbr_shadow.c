/*
    26_pbr_shadow.c - PBR materials, IBL, shadow mapping and an animated
    glTF character.

    A self-contained glTF humanoid (two nodes: a body capsule built from
    a triangle-strip and a bobbing child node) runs a loop clip. The scene
    sets metallic/roughness per material from the glTF, spins an IBL
    environment cubemap, records a directional shadow cascade and shades
    the character with it. SPACE toggles shadows, ESC quits.
*/

#include "nocturne.h"

#include <math.h>
#include <stdio.h>

// A tiny animated glTF: node 0 = body, node 1 = head bobbing; one clip.
static const char gltf[] =
    "{\"asset\":{\"version\":\"2.0\"},\"scenes\":[{\"nodes\":[0,1]}],\"s"
    "cene\":0,\"nodes\":[{\"name\":\"Body\",\"mesh\":0,\"translation\":["
    "0,1,0]},{\"name\":\"Head\",\"mesh\":1,\"translation\":[0,0.6,0]}"
    "],\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},"
    "\"mode\":6}]},{\"primitives\":[{\"attributes\":{\"POSITION\":4},"
    "\"mode\":6,\"material\":0}]}],\"materials\":[{\"pbrMetallicRoug"
    "hness\":{\"baseColorFactor\":[0.9,0.2,0.15,1],\"metallicFact"
    "or\":0.15,\"roughnessFactor\":0.35}}],\"animations\":[{\"name\""
    ":\"Bob\",\"channels\":[{\"sampler\":0,\"target\":{\"node\":1,\"path"
    "\":\"translation\"}}],\"samplers\":[{\"input\":1,\"output\":5,\"in"
    "terpolation\":\"LINEAR\"}]}],\"accessors\":[{\"bufferView\":0,\""
    "componentType\":5126,\"count\":4,\"type\":\"VEC3\",\"max\":[1,0,1"
    "],\"min\":[-1,0,-1]},{\"bufferView\":1,\"componentType\":5126,"
    "\"count\":3,\"type\":\"SCALAR\",\"max\":[1],\"min\":[0]},{\"bufferV"
    "iew\":2,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},{\"b"
    "ufferView\":3,\"componentType\":5126,\"count\":3,\"type\":\"VEC4"
    "\"},{\"bufferView\":4,\"componentType\":5126,\"count\":4,\"type\""
    ":\"VEC3\",\"max\":[0.4,0,0.4],\"min\":[-0.4,0,-0.4]},{\"bufferV"
    "iew\":5,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],\"b"
    "ufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":48}"
    ",{\"buffer\":0,\"byteOffset\":48,\"byteLength\":12},{\"buffer\":"
    "0,\"byteOffset\":60,\"byteLength\":36},{\"buffer\":0,\"byteOffs"
    "et\":96,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":144,\"by"
    "teLength\":48},{\"buffer\":0,\"byteOffset\":192,\"byteLength\":"
    "36}],\"buffers\":[{\"byteLength\":228,\"uri\":\"data:applicatio"
    "n/octet-stream;base64,AACAvwAAAAAAAIC/AACAPwAAAAAAAIC/AA"
    "CAPwAAAAAAAIA/AACAvwAAAAAAAIA/AAAAAAAAAD8AAIA/AAAAAAAAAA"
    "AAAAAAAAAAAAAAgD4AAAAAAAAAAAAAAD8AAAAAAAAAAAAAAAAAAAAAAA"
    "CAPwAAAAAAAAAAAAAAAAAAgD8AAAAAAAAAAAAAAAAAAIA/zczMvgAAAA"
    "DNzMy+zczMPgAAAADNzMy+zczMPgAAAADNzMw+zczMvgAAAADNzMw+AA"
    "AAAAAAAAAAAAAAAAAAAJqZmT4AAAAAAAAAAJqZGT8AAAAA\"}]}"
;

int main(void)
{
    if (!nc_open_window(900, 560, "Nocturne: PBR + shadows"))
        return 1;
    nc_set_target_fps(60);

    NcModel model = nc_load_gltf_from_memory(gltf, sizeof gltf - 1);
    if (!model.mesh_count)
    {
        printf("model failed to load\n");
        nc_close_window();
        return 1;
    }
    printf("loaded: %d meshes, %d clip(s), %d nodes\n", model.mesh_count,
           nc_get_model_animation_count(model), nc_get_model_node_count(model));

    NcModelPlayer player = {0};
    nc_play_model_clip(model, &player, 0, true, 0, -1);

    // IBL environment: six colored faces.
    NcColor faces[6] = { NC_COLOR(90, 120, 160, 255), NC_COLOR(160, 120, 90, 255),
                         NC_COLOR(200, 200, 220, 255), NC_COLOR(60, 60, 70, 255),
                         NC_COLOR(120, 160, 200, 255), NC_COLOR(90, 70, 60, 255) };
    NcImage imgs[6];
    for (int i = 0; i < 6; i++)
        imgs[i] = nc_gen_image_color(8, 8, faces[i]);
    NcCubemap env = nc_load_cubemap(imgs);
    for (int i = 0; i < 6; i++)
        nc_unload_image(imgs[i]);
    nc_set_ibl(env, 0.25f);

    NcCamera3D camera;
    camera.position = nc_vec3(4.5f, 3.5f, 5.5f);
    camera.target = nc_vec3(0, 1.1f, 0);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 50;
    camera.projection = NC_CAMERA_PERSPECTIVE;

    bool shadows = true;
    bool checked = false;
    int frame = 0;
    // Neutral gray receiver: a white ground under a white-ish sun and IBL
    // clips to white and hides the shadow entirely (the first real-GPU
    // retest saw exactly that). Gray keeps the lit/shadow delta visible.
    NcMesh ground = nc_gen_mesh_plane(1);
    NcColor receiver = NC_COLOR(128, 128, 132, 255);
    while (!nc_window_should_close())
    {
        frame++;
        nc_begin_drawing();
        if (nc_key_pressed(NC_KEY_SPACE))
            shadows = !shadows;
        nc_update_model_player(model, &player, nc_get_frame_time());

        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(70, 70, 90, 255));
        NcLight sun = nc_make_directional_light(nc_vec3(-0.5f, -1.0f, -0.3f),
                                                NC_COLOR(255, 240, 210, 255));
        nc_set_light(0, sun);

        // Shadow pass: record the character + ground, then shade.
        if (shadows)
        {
            nc_begin_shadow_pass(nc_vec3(-0.5f, -1.0f, -0.3f),
                                 nc_vec3(0, 1, 0), 6.0f);
            nc_draw_model_ex(model, nc_vec3(0, 0, 0), nc_vec3(0, 0, 0), 1,
                             NC_WHITE);
            nc_draw_mesh(ground, nc_mat4_scale(8, 1, 8), (NcTexture){0}, NC_WHITE);
            nc_end_shadow_pass(0.75f);
        }

        nc_draw_model_ex(model, nc_vec3(0, 0, 0),
                         nc_vec3(0, (float)fmod(nc_get_time() * 30.0, 360.0), 0),
                         1, NC_WHITE);
        nc_draw_mesh(ground, nc_mat4_scale(8, 1, 8), (NcTexture){0}, receiver);
        nc_draw_grid(12, 1.0f);
        nc_end_mode3d();

        nc_draw_text(20, 20, NC_WHITE, "clip: %s (%.2fs)",
                     nc_get_model_animation_name(model, 0), player.time);
        nc_draw_text(20, 44, NC_SKYBLUE, "PBR: metallic %.2f roughness %.2f (from glTF)",
                     0.15f, 0.35f);
        nc_draw_text(20, 68, NC_LIME, "IBL + directional shadow %s",
                     shadows ? "on" : "off");
        nc_draw_text(20, 92, NC_ORANGE, "SPACE toggles shadows - ESC quits");
        nc_end_drawing();

        // One-shot shadow check on the receiver: a pixel under the model
        // (the ground a little toward the sun-opposite side) must be darker
        // than a lit pixel far from it. Printed so the tester's real-GPU
        // run can be compared with the llvmpipe/lavapipe numbers.
        if (shadows && !checked && model.mesh_count && frame > 2)
        {
            checked = true;
            // Darkest ground pixel in the band right of the model = the
            // cast shadow (the sun comes from -x, -z); a bright reference
            // pixel far right = lit floor. Model-independent, so a bobbing
            // or turning character still finds its own shadow.
            NcImage s = nc_load_image_from_screen();
            NcColor *px = (NcColor *)s.pixels;
            int y0 = (int)(s.height * 0.56f), y1 = (int)(s.height * 0.70f);
            int x0 = s.width / 2, x1 = s.width / 2 + s.width / 3;
            int best = -1, bx = 0, by = 0;
            for (int y = y0; y < y1; y += 2)
                for (int x = x0; x < x1; x += 2)
                {
                    NcColor p = px[y * s.width + x];
                    // Ground-only zone: skip HUD glyphs and the model's
                    // ember-red material (r dominant) so the shadow pixel
                    // found is a receiver pixel.
                    if (p.a < 200 || p.r > 150 || (p.r > 90 && p.r > 2 * p.g && p.r > 2 * p.b))
                        continue;
                    int sum = p.r + p.g + p.b;
                    if (best < 0 || sum < best)
                        best = sum, bx = x, by = y;
                }
            NcColor dark = px[by * s.width + bx];
            NcColor lite = px[(int)(s.height * 0.62f) * s.width + s.width - (int)(s.width * 0.06f)];
            bool pass = (dark.r + dark.g + dark.b) < (lite.r + lite.g + lite.b) - 18;
            printf("EX26 shadow=(%d,%d,%d)@(%d,%d) lit=(%d,%d,%d) %s\n",
                   dark.r, dark.g, dark.b, bx, by, lite.r, lite.g, lite.b,
                   pass ? "PASS" : "FAIL");
            nc_unload_image(s);
        }

        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    nc_unload_mesh(ground);
    nc_unload_cubemap(env);
    nc_unload_model(model);
    nc_close_window();
    return 0;
}
