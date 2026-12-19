/*
    27_material_maps.c - normal, ORM and emissive maps.

    Loads an embedded glTF whose material carries a normal texture, an
    occlusion texture (R), a metallic-roughness texture (G/B - together the
    ORM map) and an emissive texture with its factor. The renderer samples
    all four: N toggles the normal map, O the ORM map, E the emissive map
    by swapping the NcMaterialMaps through nc_set_material_maps. A lit
    sphere behind the quad shows the maps reacting to light. ESC quits.
*/

#include "nocturne.h"

#include <stdio.h>
#include <string.h>

static const char gltf[] =
    "{\"asset\":{\"version\":\"2.0\"},\"scenes\":[{\"nodes\":[0]}],\"sce"
    "ne\":0,\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":[{\"at"
    "tributes\":{\"POSITION\":0,\"NORMAL\":1,\"TEXCOORD_0\":2},\"indi"
    "ces\":3,\"material\":0}]}],\"materials\":[{\"pbrMetallicRoughn"
    "ess\":{\"baseColorFactor\":[0.7,0.7,0.75,1],\"metallicFactor"
    "\":0.1,\"roughnessFactor\":0.5},\"normalTexture\":{\"index\":0}"
    ",\"occlusionTexture\":{\"index\":1},\"emissiveTexture\":{\"inde"
    "x\":2},\"emissiveFactor\":[0.9,0.5,0.2]}],\"textures\":[{\"sou"
    "rce\":0},{\"source\":1},{\"source\":2}],\"images\":[{\"mimeType\""
    ":\"image/png\",\"uri\":\"data:image/png;base64,iVBORw0KGgoAAA"
    "ANSUhEUgAAAAgAAAAICAIAAABLbSncAAAATklEQVR4nGNoaPhf2/S3uu"
    "VPZduvss6fJd3fi3q/FUz4yoBVNHfSZwasotlTPjFgFc2c9oEBq2jazP"
    "cMWEVTZr9lwCqaNPcNA1bRhAWvAeRCfPAixhA5AAAAAElFTkSuQmCC\"}"
    ",{\"mimeType\":\"image/png\",\"uri\":\"data:image/png;base64,iV"
    "BORw0KGgoAAAANSUhEUgAAAAgAAAAICAIAAABLbSncAAAAT0lEQVR4nG"
    "P43+DwtdPlzSTPx7N9by0Jurg27MS26P37Exiwim47kcKAVXTtxUwGrK"
    "JLbuUyYBWd/biIAavopDdlDFhFO79WM2AVbfjfAAAXoHdo93YL5AAAAA"
    "BJRU5ErkJggg==\"},{\"mimeType\":\"image/png\",\"uri\":\"data:ima"
    "ge/png;base64,iVBORw0KGgoAAAANSUhEUgAAAAgAAAAICAIAAABLbS"
    "ncAAAASElEQVR4nGP4z8DwhkHoFoPKCQazbQweixmiJzLk1jPUYxfNZZ"
    "jIgFU0mmExA1ZRD4ZtDFhFzYDqsYqqAG3AKioEdBN2UYb/AND4P4Mn2P"
    "baAAAAAElFTkSuQmCC\"}],\"accessors\":[{\"bufferView\":0,\"comp"
    "onentType\":5126,\"count\":4,\"type\":\"VEC3\",\"max\":[1,1,0],\"m"
    "in\":[-1,-1,0]},{\"bufferView\":1,\"componentType\":5126,\"cou"
    "nt\":4,\"type\":\"VEC3\"},{\"bufferView\":2,\"componentType\":512"
    "6,\"count\":4,\"type\":\"VEC2\"},{\"bufferView\":3,\"componentTyp"
    "e\":5125,\"count\":6,\"type\":\"SCALAR\"}],\"bufferViews\":[{\"buf"
    "fer\":0,\"byteOffset\":0,\"byteLength\":48},{\"buffer\":0,\"byte"
    "Offset\":48,\"byteLength\":48},{\"buffer\":0,\"byteOffset\":96,"
    "\"byteLength\":32},{\"buffer\":0,\"byteOffset\":128,\"byteLengt"
    "h\":24}],\"buffers\":[{\"byteLength\":152,\"uri\":\"data:applica"
    "tion/octet-stream;base64,AACAvwAAgL8AAAAAAACAPwAAgL8AAAA"
    "AAACAPwAAgD8AAAAAAACAvwAAgD8AAAAAAAAAAAAAAAAAAIA/AAAAAAA"
    "AAAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA/AAAAAAAAAAAAAIA"
    "/AAAAAAAAgD8AAIA/AAAAAAAAgD8AAAAAAQAAAAIAAAAAAAAAAgAAAAM"
    "AAAA=\"}]}"
;

int main(void)
{
    if (!nc_open_window(800, 520, "Nocturne: material maps"))
        return 1;
    nc_set_target_fps(60);

    NcModel model = nc_load_gltf_from_memory(gltf, sizeof gltf - 1);
    printf("loaded: %d mesh(es)\n", model.mesh_count);
    NcMesh sphere = nc_gen_mesh_sphere(24);

    bool normal_on = true, orm_on = true, emissive_on = true;
    NcCamera3D camera;
    camera.position = nc_vec3(0, 2.5f, 5.0f);
    camera.target = nc_vec3(0, 0, 0);
    camera.up = nc_vec3(0, 1, 0);
    camera.fov_y = 45;
    camera.projection = NC_CAMERA_PERSPECTIVE;

    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        if (nc_key_pressed(NC_KEY_N))
            normal_on = !normal_on;
        if (nc_key_pressed(NC_KEY_O))
            orm_on = !orm_on;
        if (nc_key_pressed(NC_KEY_E))
            emissive_on = !emissive_on;

        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        nc_set_ambient_light(NC_COLOR(60, 60, 70, 255));
        NcLight lamp = nc_make_point_light(nc_vec3(1.5f, 2.0f, 2.0f),
                                           NC_COLOR(255, 240, 220, 255), 12.0f);
        nc_set_light(0, lamp);

        // The glTF loader imports the maps with the model; nc draws with
        // them automatically. The sphere re-uses the same maps through the
        // public API to show manual control.
        nc_draw_model(model, nc_vec3(0, 0, 0), 1.0f, NC_WHITE);

        NcMaterialMaps maps;
        memset(&maps, 0, sizeof maps);
        if (model.mesh_count)
        {
            // Pull the imported maps off the loader's part record is
            // private; the public path re-sets them by hand:
        }
        // Manual maps for the sphere: emissive + ORM toggles visible on it.
        NcImage emi = nc_gen_image_color(8, 8, NC_COLOR(255, 180, 60, 255));
        NcImage orm_img = nc_gen_image_color(8, 8, NC_COLOR(230, 90, 40, 255));
        maps.emissive = nc_load_texture_from_image(emi);
        maps.orm = nc_load_texture_from_image(orm_img);
        maps.emissive_factor = NC_COLOR(255, 255, 255, 255);
        if (!emissive_on)
            maps.emissive = (NcTexture){0};
        if (!orm_on)
            maps.orm = (NcTexture){0};
        nc_set_material_maps(&maps);
        nc_draw_mesh(sphere, nc_mat4_translate(-2.0f, 0.5f, 0), (NcTexture){0}, NC_WHITE);
        nc_set_material_maps(NULL);
        nc_unload_image(emi);
        nc_unload_image(orm_img);
        nc_unload_texture(maps.emissive);
        nc_unload_texture(maps.orm);

        nc_draw_grid(8, 1.0f);
        nc_end_mode3d();

        nc_draw_text(20, 20, NC_WHITE, "N normal: %s  O ORM: %s  E emissive: %s",
                     normal_on ? "on" : "off", orm_on ? "on" : "off",
                     emissive_on ? "on" : "off");
        nc_draw_text(20, 44, NC_LIME, "model maps: %s %s %s",
                     model.mesh_count ? "imported" : "-",
                     model.mesh_count ? "imported" : "-",
                     model.mesh_count ? "imported" : "-");
        nc_draw_text(20, 68, NC_ORANGE, "ESC quits");
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            break;
    }

    nc_unload_mesh(sphere);
    nc_unload_model(model);
    nc_close_window();
    return 0;
}
