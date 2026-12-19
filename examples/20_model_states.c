// A self-contained glTF crystal with two translation clips.
#include "nocturne.h"

static const char crystal[] =
    "{\"asset\":{\"version\":\"2.0\"},\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"attributes\":{"
    "\"POSITION\":0}}]}],\"animations\":[{\"name\":\"Hover\",\"samplers\":[{\"input\":1,\"output\":2}],\"cha"
    "nnels\":[{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"translation\"}}]},{\"name\":\"Leap\",\"sampler"
    "s\":[{\"input\":3,\"output\":4}],\"channels\":[{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"translat"
    "ion\"}}]}],\"accessors\":[{\"bufferView\":0,\"componentType\":5126,\"count\":36,\"type\":\"VEC3\",\"mi"
    "n\":[-0.7,-0.8,-0.607],\"max\":[0.7,1,0.607]},{\"bufferView\":1,\"componentType\":5126,\"count\":"
    "3,\"type\":\"SCALAR\",\"min\":[0],\"max\":[2]},{\"bufferView\":2,\"componentType\":5126,\"count\":3,\"t"
    "ype\":\"VEC3\"},{\"bufferView\":3,\"componentType\":5126,\"count\":6,\"type\":\"SCALAR\",\"min\":[0],\"m"
    "ax\":[0.92]},{\"bufferView\":4,\"componentType\":5126,\"count\":6,\"type\":\"VEC3\"}],\"bufferViews\""
    ":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":432},{\"buffer\":0,\"byteOffset\":432,\"byteLength\""
    ":12},{\"buffer\":0,\"byteOffset\":444,\"byteLength\":36},{\"buffer\":0,\"byteOffset\":480,\"byteLen"
    "gth\":24},{\"buffer\":0,\"byteOffset\":504,\"byteLength\":72}],\"buffers\":[{\"byteLength\":576,\"ur"
    "i\":\"data:application/octet-stream;base64,AAAAAAAAgD8AAAAAMzOzPgAAAAAXMRs/MzMzPwAAAAAAAAA"
    "AAAAAAM3MTL8AAAAAMzMzPwAAAAAAAAAAMzOzPgAAAAAXMRs/AAAAAAAAgD8AAAAAMzOzvgAAAAAXMRs/MzOzPgA"
    "AAAAXMRs/AAAAAM3MTL8AAAAAMzOzPgAAAAAXMRs/MzOzvgAAAAAXMRs/AAAAAAAAgD8AAAAAMzMzvwAAAABFq8U"
    "kMzOzvgAAAAAXMRs/AAAAAM3MTL8AAAAAMzOzvgAAAAAXMRs/MzMzvwAAAABFq8UkAAAAAAAAgD8AAAAAMzOzvgA"
    "AAAAXMRu/MzMzvwAAAABFq8UkAAAAAM3MTL8AAAAAMzMzvwAAAABFq8UkMzOzvgAAAAAXMRu/AAAAAAAAgD8AAAA"
    "AMzOzPgAAAAAXMRu/MzOzvgAAAAAXMRu/AAAAAM3MTL8AAAAAMzOzvgAAAAAXMRu/MzOzPgAAAAAXMRu/AAAAAAA"
    "AgD8AAAAAMzMzPwAAAABFq0WlMzOzPgAAAAAXMRu/AAAAAM3MTL8AAAAAMzOzPgAAAAAXMRu/MzMzPwAAAABFq0W"
    "lAAAAAAAAgD8AAABAAAAAAM3MjD8AAAAAAAAAADMzsz8AAAAAAAAAAM3MjD8AAAAAAAAAAI/C9T3sUbg+j8L1Prg"
    "eRT8fhWs/AAAAAJqZmT8AAAAAAAAAAJqZWT8AAAAAAAAAAM3MPEAAAAAAAAAAAAAAQEAAAAAAAAAAAJqZWT8AAAA"
    "AAAAAAJqZmT8AAAAA\"}]}";

int main(void)
{
    if (!nc_open_window(880, 540, "Nocturne: animation states"))
        return 1;

    NcModel model = nc_load_gltf_from_memory(crystal, sizeof crystal - 1);
    enum { HOVER, LEAP };
    enum { JUMP = 1 };
    const NcModelState states[] = {{0, true}, {1, false}};
    const NcModelTransition rules[] = {
        {.from = HOVER, .to = LEAP, .required = JUMP, .fade_seconds = 0.1f},
        {.from = LEAP, .to = HOVER, .on_finish = true, .fade_seconds = 0.18f}
    };
    NcModelMachine machine;
    if (!nc_start_model_machine(model, &machine, states, 2, rules, 2, HOVER, -1))
    {
        nc_unload_model(model);
        nc_close_window();
        return 1;
    }

    NcCamera3D camera = {{4, 3.2f, 6}, {0, 1.8f, 0}, {0, 1, 0}, 44, NC_CAMERA_PERSPECTIVE};
    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        bool jump = nc_key_pressed(NC_KEY_SPACE) || nc_mouse_button_pressed(NC_MOUSE_BUTTON_LEFT);
        nc_update_model_machine(model, &machine, jump ? JUMP : 0, nc_get_frame_time());
        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_draw_grid(14, 1);
        nc_draw_model_ex(model, nc_vec3(0, 0, 0), nc_vec3(0, (float)nc_get_time() * 40, 0),
                         1, machine.state == LEAP ? NC_ORANGE : NC_SKYBLUE);
        nc_end_mode3d();
        nc_draw_text(24, 24, NC_WHITE, "SPACE or tap to jump");
        nc_draw_text(24, 50, NC_SKYBLUE, "%s   %.2f s",
                     nc_get_model_animation_name(model, machine.player.clip), machine.elapsed);
        nc_end_drawing();
        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }
    nc_unload_model(model);
    nc_close_window();
    return 0;
}
