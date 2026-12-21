// Animated glTF, image-based lighting and a directional shadow. SPACE
// toggles the shadow without stopping the animation. No external assets.
#include "nocturne.h"
#include "shadow_check.h"

#include <math.h>

// Two nodes instance the same unit box. Its six faces have separate
// vertices so generated normals stay flat. The final two buffer views
// contain key times (0, .5, 1) and the head's three translations.
static const char gltf[] =
    "{\"asset\":{\"version\":\"2.0\"},\"scenes\":[{\"nodes\":[0,1]}],\"scene\":0,"
    "\"nodes\":[{\"name\":\"Body\",\"mesh\":0,\"translation\":[0,0.7,0],\"scale\":[1,1.4,0.7]},"
    "{\"name\":\"Head\",\"mesh\":0,\"translation\":[0,1.96,0],\"scale\":[1.25,0.9,1]}],"
    "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"indices\":1,\"material\":0}]}],"
    "\"materials\":[{\"pbrMetallicRoughness\":{\"baseColorFactor\":[0.9,0.3,0.15,1],"
    "\"metallicFactor\":0.15,\"roughnessFactor\":0.35}}],"
    "\"animations\":[{\"name\":\"Bob\",\"channels\":[{\"sampler\":0,\"target\":{\"node\":1,\"path\":\"translation\"}}],"
    "\"samplers\":[{\"input\":2,\"output\":3,\"interpolation\":\"LINEAR\"}]}],"
    "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":24,\"type\":\"VEC3\","
    "\"max\":[0.5,0.5,0.5],\"min\":[-0.5,-0.5,-0.5]},"
    "{\"bufferView\":1,\"componentType\":5121,\"count\":36,\"type\":\"SCALAR\"},"
    "{\"bufferView\":2,\"componentType\":5126,\"count\":3,\"type\":\"SCALAR\",\"max\":[1],\"min\":[0]},"
    "{\"bufferView\":3,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"}],"
    "\"bufferViews\":[{\"buffer\":0,\"byteLength\":288},{\"buffer\":0,\"byteOffset\":288,\"byteLength\":36},"
    "{\"buffer\":0,\"byteOffset\":324,\"byteLength\":12},{\"buffer\":0,\"byteOffset\":336,\"byteLength\":36}],"
    "\"buffers\":[{\"byteLength\":372,\"uri\":\"data:application/octet-stream;base64,"
    "AAAAvwAAAL8AAAC/AAAAvwAAAD8AAAC/AAAAPwAAAD8AAAC/AAAAPwAAAL8AAAC/AAAAvwAA"
    "AL8AAAA/AAAAPwAAAL8AAAA/AAAAPwAAAD8AAAA/AAAAvwAAAD8AAAA/AAAAvwAAAL8AAAC/"
    "AAAAvwAAAL8AAAA/AAAAvwAAAD8AAAA/AAAAvwAAAD8AAAC/AAAAPwAAAL8AAAC/AAAAPwAA"
    "AD8AAAC/AAAAPwAAAD8AAAA/AAAAPwAAAL8AAAA/AAAAvwAAAD8AAAC/AAAAvwAAAD8AAAA/"
    "AAAAPwAAAD8AAAA/AAAAPwAAAD8AAAC/AAAAvwAAAL8AAAC/AAAAPwAAAL8AAAC/AAAAPwAA"
    "AL8AAAA/AAAAvwAAAL8AAAA/AAECAAIDBAUGBAYHCAkKCAoLDA0ODA4PEBESEBITFBUWFBYX"
    "AAAAAAAAAD8AAIA/AAAAAEjh+j8AAAAAAAAAAClcD0AAAAAAAAAAAEjh+j8AAAAA\"}]}";

int main(void)
{
    if (!nc_open_window(900, 560, "Nocturne: PBR + shadows"))
        return 1;
    nc_set_target_fps(60);
    NcModel model = nc_load_gltf_from_memory(gltf, sizeof gltf - 1);
    NcModelPlayer player = {0};
    if (!model.mesh_count || !nc_play_model_clip(model, &player, 0, true, 0, -1))
    {
        nc_unload_model(model);
        nc_close_window();
        return 1;
    }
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
    NcCamera3D camera = {{4.5f, 3.5f, 5.5f}, {0, 1.1f, 0}, {0, 1, 0}, 50, NC_CAMERA_PERSPECTIVE};
    NcVec3 sun = {-0.9f, -1, 0.35f};
    nc_set_light(0, nc_make_directional_light(sun, NC_COLOR(255, 240, 210, 255)));
    nc_set_ambient_light(NC_COLOR(70, 70, 90, 255));
    bool shadows = true, failed = false;
    NcImage reference = {0};
    int frame = 0;
    float angle = 0;
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        if (frame < 5)
            ++frame;
        bool toggle = nc_key_pressed(NC_KEY_SPACE);
        if (toggle)
            shadows = !shadows;
        // Freeze both passes for the initial unshadowed/shadowed comparison.
        if (frame > 4)
        {
            float dt = nc_get_frame_time();
            nc_update_model_player(model, &player, dt);
            angle = fmodf(angle + dt * 30, 360);
        }
        NcVec3 rotation = {0, angle, 0};
        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        // A map persists until replaced. Clear it once when toggling off.
        bool active = frame > 3 && (shadows || toggle) &&
                      nc_begin_shadow_pass(sun, nc_vec3(0, 1, 0), 6);
        if (active)
        {
            if (shadows)
                nc_draw_model_ex(model, (NcVec3){0}, rotation, 1, NC_WHITE);
            nc_end_shadow_pass(shadows ? 0.85f : 0);
        }
        nc_draw_model_ex(model, (NcVec3){0}, rotation, 1, NC_WHITE);
        nc_draw_plane((NcVec3){0}, (NcVec2){8, 8}, NC_COLOR(145, 145, 152, 255));
        nc_end_mode3d();
        nc_draw_text(20, 20, NC_WHITE, "clip: %s (%.2fs)", nc_get_model_animation_name(model, 0), player.time);
        nc_draw_text(20, 44, NC_SKYBLUE, "PBR: metallic 0.15 roughness 0.35 (from glTF)");
        nc_draw_text(20, 68, NC_LIME, "IBL + directional shadow %s", !shadows ? "off" : active ? "on" : "unavailable");
        nc_draw_text(20, 92, NC_ORANGE, "SPACE toggles shadows - ESC quits");
        nc_end_drawing();
        if (frame == 3)
            reference = nc_load_image_from_screen();
        if (frame == 4)
        {
            failed = active && shadows && !check_shadow("EX26 directional", reference);
            nc_unload_image(reference);
            reference = (NcImage){0};
        }
        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }
    nc_unload_image(reference);
    nc_unload_cubemap(env);
    nc_unload_model(model);
    nc_close_window();
    return failed ? 1 : 0;
}
