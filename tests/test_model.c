/*
    test_model.c - dedicated coverage for the model pipeline.

    The glTF loader, OBJ/MTL loader, animation player, state machine and
    the mesh upload/update/bounds/frustum APIs are exercised with real
    fixtures: a glTF written as JSON, a GLB built at runtime with the
    binary container format, and OBJ/MTL text files. Rendering is verified
    by pixel readback; animation math by node transforms.
*/

#include "nocturne.h"
#include "test_paths.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures = 0;

static void check(bool ok, const char *what)
{
    printf("  %-4s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok)
        failures++;
}

static bool pixel_is(NcImage shot, int x, int y, NcColor want, int tolerance)
{
    if (x < 0 || y < 0 || x >= shot.width || y >= shot.height)
        return false;
    NcColor got = shot.pixels[y * shot.width + x];
    int dr = got.r > want.r ? got.r - want.r : want.r - got.r;
    int dg = got.g > want.g ? got.g - want.g : want.g - got.g;
    int db = got.b > want.b ? got.b - want.b : want.b - got.b;
    return dr <= tolerance && dg <= tolerance && db <= tolerance;
}

static bool close_f(float a, float b, float eps)
{
    return fabsf(a - b) <= eps;
}

static NcCamera3D front_camera(void)
{
    NcCamera3D cam;
    cam.position = (NcVec3){ 0.0f, 1.5f, 6.0f };
    cam.target = (NcVec3){ 0.0f, 0.5f, 0.0f };
    cam.up = (NcVec3){ 0.0f, 1.0f, 0.0f };
    cam.fov_y = 60.0f;
    cam.projection = NC_CAMERA_PERSPECTIVE;
    return cam;
}

// A quad at y=0 facing up, two triangles, white.
static const NcVertex3D quad_verts[4] = {
    { -1, 0, -1, 0, 1, 0, 0, 0, 1, 1, 1, 1 },
    {  1, 0, -1, 0, 1, 0, 1, 0, 1, 1, 1, 1 },
    {  1, 0,  1, 0, 1, 0, 1, 1, 1, 1, 1, 1 },
    { -1, 0,  1, 0, 1, 0, 0, 1, 1, 1, 1, 1 }
};
static const unsigned int quad_indices[6] = { 0, 1, 2, 0, 2, 3 };

static void write_obj_fixture(const char *obj, const char *mtl, const char *png)
{
    // A pyramid: 4 side triangles + base, two material groups.
    FILE *f = fopen(mtl, "w");
    if (f)
    {
        fprintf(f,
                "newmtl red\n"
                "Kd 1.0 0.1 0.1\n"
                "d 1.0\n"
                "newmtl blue\n"
                "Kd 0.1 0.2 1.0\n"
                "d 0.5\n"
                "map_Kd %s\n", png);
        fclose(f);
    }
    f = fopen(obj, "w");
    if (f)
    {
        fprintf(f,
                "mtllib pyramid.mtl\n"
                "v 0.0 1.0 0.0\n"
                "v -1.0 0.0 1.0\n"
                "v 1.0 0.0 1.0\n"
                "v 1.0 0.0 -1.0\n"
                "v -1.0 0.0 -1.0\n"
                "vn 0.0 1.0 0.0\n"
                "vn -0.7 0.7 0.7\n"
                "vn 0.7 0.7 0.7\n"
                "vn 0.7 0.7 -0.7\n"
                "vn -0.7 0.7 -0.7\n"
                "usemtl red\n"
                "f 1//1 2//2 3//3\n"
                "f 1//1 3//3 4//4\n"
                "usemtl blue\n"
                "f 1//1 4//4 5//5\n"
                "f 1//1 5//5 2//2\n");
        fclose(f);
    }
}

// A glTF JSON string: one node, one quad mesh, one clip translating the
// node from rest to +2 on X over one second, plus a rotation channel.
static const char gltf_json[] =
    "{\"asset\":{\"version\":\"2.0\"},"
    "\"scenes\":[{\"nodes\":[0]}],\"scene\":0,"
    "\"nodes\":[{\"name\":\"Quad\",\"mesh\":0,\"translation\":[0,0,0]}],"
    "\"meshes\":[{\"primitives\":[{\"attributes\":{\"POSITION\":0},\"mode\":6}]}],"
    "\"animations\":[{\"name\":\"Slide\",\"channels\":["
    "{\"sampler\":0,\"target\":{\"node\":0,\"path\":\"translation\"}},"
    "{\"sampler\":1,\"target\":{\"node\":0,\"path\":\"rotation\"}}],"
    "\"samplers\":[{\"input\":1,\"output\":2,\"interpolation\":\"LINEAR\"},"
    "{\"input\":1,\"output\":3,\"interpolation\":\"LINEAR\"}]}],"
    "\"accessors\":["
    "{\"bufferView\":0,\"componentType\":5126,\"count\":4,\"type\":\"VEC3\","
    "\"max\":[1,0,1],\"min\":[-1,0,-1]},"
    "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"SCALAR\","
    "\"max\":[1.0],\"min\":[0.0]},"
    "{\"bufferView\":2,\"componentType\":5126,\"count\":3,\"type\":\"VEC3\"},"
    "{\"bufferView\":3,\"componentType\":5126,\"count\":3,\"type\":\"VEC4\"}],"
    "\"bufferViews\":["
    "{\"buffer\":0,\"byteOffset\":0,\"byteLength\":48},"
    "{\"buffer\":0,\"byteOffset\":48,\"byteLength\":12},"
    "{\"buffer\":0,\"byteOffset\":60,\"byteLength\":36},"
    "{\"buffer\":0,\"byteOffset\":96,\"byteLength\":48}],"
    "\"buffers\":[{\"byteLength\":144,\"uri\":\"data:application/octet-stream;base64,"
    "AACAvwAAAAAAAIC/AACAPwAAAAAAAIC/AACAPwAAAAAAAIA/AACAvwAA"
    "AAAAAIA/AAAAAAAAAD8AAIA/AAAAAAAAAAAAAAAAAACAPwAAgD4AAAAA"
    "AAAAQAAAAD8AAAAAAAAAAAAAAAAAAAAAAACAPwAAAAAAAAAAAAAAAAAA"
    "gD8AAAAAAAAAAAAAAAAAAIA/"
    "\"}]}";

// The same scene as a GLB: 12-byte header, 20-byte JSON chunk, BIN chunk.
// Built at runtime so the test owns the byte layout.
static unsigned char *build_glb(int *bytes_out)
{
    // BIN data mirrors the glTF buffer above: 4 positions, 3 times,
    // 3 translations, 3 rotations (identity quats).
    static const float bin[36] = {
        -1, 0, -1,   1, 0, -1,   1, 0, 1,   -1, 0, 1,   // positions
        0, 0.5f, 1,                                           // times
        0, 0, 0,   1, 0.25f, 0,   2, 0.5f, 0,              // translations
        0, 0, 0, 1,  0, 0, 0, 1,  0, 0, 0, 1               // rotations
    };
    // JSON kept minimal: node 0 -> mesh 0 (triangle strip), one sampler.
    static const char json[] =
        "{\"asset\":{\"version\":\"2.0\"},\"scenes\":[{\"nodes\":[0]}],"
        "\"nodes\":[{\"mesh\":0}],\"meshes\":[{\"primitives\":["
        "{\"attributes\":{\"POSITION\":0},\"mode\":6}]}],"
        "\"animations\":[{\"channels\":[{\"sampler\":0,"
        "\"target\":{\"node\":0,\"path\":\"translation\"}}],"
        "\"samplers\":[{\"input\":1,\"output\":2}]}],"
        "\"accessors\":[{\"bufferView\":0,\"componentType\":5126,"
        "\"count\":4,\"type\":\"VEC3\",\"max\":[1,0,1],\"min\":[-1,0,-1]},"
        "{\"bufferView\":1,\"componentType\":5126,\"count\":3,\"type\":\"SCALAR\","
        "\"max\":[1],\"min\":[0]},{\"bufferView\":2,\"componentType\":5126,"
        "\"count\":3,\"type\":\"VEC3\"}],"
        "\"bufferViews\":[{\"buffer\":0,\"byteOffset\":0,\"byteLength\":48},"
        "{\"buffer\":0,\"byteOffset\":48,\"byteLength\":12},"
        "{\"buffer\":0,\"byteOffset\":60,\"byteLength\":36}],"
        "\"buffers\":[{\"byteLength\":96}]}";

    int json_len = (int)strlen(json);
    int bin_len = 96;   // 24 floats: 4 pos, 3 time, 9 translation, 8 spare
    // Pad both chunks to 4-byte boundaries for the container format.
    int json_pad = (4 - json_len % 4) % 4;
    int bin_pad = (4 - bin_len % 4) % 4;
    int total = 12 + 8 + json_len + json_pad + 8 + bin_len + bin_pad;
    unsigned char *glb = malloc((size_t)total);
    if (!glb)
        return NULL;

    unsigned char *p = glb;
    memcpy(p, "glTF", 4);                          p += 4;   // magic
    p[0] = 2; p[1] = 0; p[2] = 0; p[3] = 0;       p += 4;   // version
    p[0] = total & 0xFF; p[1] = (total >> 8) & 0xFF;
    p[2] = (total >> 16) & 0xFF; p[3] = (total >> 24) & 0xFF; p += 4;
    // Chunk length includes the space padding to the 4-byte boundary.
    int json_chunk_len = json_len + json_pad;
    p[0] = json_chunk_len & 0xFF; p[1] = (json_chunk_len >> 8) & 0xFF;
    p[2] = (json_chunk_len >> 16) & 0xFF; p[3] = (json_chunk_len >> 24) & 0xFF; p += 4;
    memcpy(p, "JSON", 4);                           p += 4;
    memcpy(p, json, (size_t)json_len);              p += json_len;
    for (int i = 0; i < json_pad; i++) *p++ = ' ';
    p[0] = bin_len & 0xFF; p[1] = (bin_len >> 8) & 0xFF;
    p[2] = (bin_len >> 16) & 0xFF; p[3] = (bin_len >> 24) & 0xFF; p += 4;
    memcpy(p, "BIN\x00", 4);                        p += 4;
    memcpy(p, bin, (size_t)bin_len);                p += bin_len;
    for (int i = 0; i < bin_pad; i++) *p++ = 0;
    *bytes_out = total;
    return glb;
}

static void write_gltf_file(const char *path)
{
    FILE *f = fopen(path, "w");
    if (f)
    {
        fwrite(gltf_json, 1, sizeof(gltf_json) - 1, f);
        fclose(f);
    }
}

int main(void)
{
    printf("== model ==\n");
    nc_set_log_level(NC_LOG_ERROR);

    // --- everything is safe before a window exists ---
    {
        NcModelPlayer player = {0};
        NcModelMachine machine;
        check(!nc_load_model(NULL).mesh_count, "load_model(NULL) is safe");
        check(!nc_load_model("/nonexistent/no.obj").mesh_count, "missing file returns empty");
        check(!nc_load_gltf_from_memory("{}", 2).mesh_count, "bad gltf from memory rejected");
        check(!nc_load_gltf_from_memory(NULL, 100).mesh_count, "NULL memory rejected");
        check(!nc_load_gltf_from_memory("x", 0).mesh_count, "zero length rejected");
        check(!nc_load_mesh_from_obj(NULL).vbo, "obj mesh NULL path is safe");
        check(nc_get_model_node_count((NcModel){0}) == 0, "node count of empty model is 0");
        check(nc_get_model_animation_count((NcModel){0}) == 0, "animation count of empty model");
        check(!nc_get_model_animation_name((NcModel){0}, 0)[0], "animation name is empty string");
        check(nc_get_model_animation_duration((NcModel){0}, 0) == 0, "duration of empty model");
        check(!nc_sample_model_animation((NcModel){0}, 0, 0, false), "sample empty model");
        check(!nc_blend_model_animations((NcModel){0}, 0, 0, 0, 0, 0.5f, false),
              "blend empty model");
        check(!nc_play_model_clip((NcModel){0}, &player, 0, true, 0, -1), "play on empty model");
        check(!nc_update_model_player((NcModel){0}, &player, 0.1f), "update player on empty model");
        check(nc_update_model_player((NcModel){0}, NULL, 0.1f) == false, "update player NULL");
        check(!nc_start_model_machine((NcModel){0}, &machine, NULL, 0, NULL, 0, 0, -1),
              "machine on empty model");
        check(nc_get_model_node_name((NcModel){0}, 0)[0] == '\0',
              "node name of empty model is empty");
        check(nc_get_model_node_parent((NcModel){0}, 0) == -1, "node parent of empty model");
        check(nc_get_model_camera_count((NcModel){0}) == 0, "camera count of empty model");
        NcCamera3D cam_out;
        check(!nc_get_model_camera((NcModel){0}, 0, &cam_out), "camera query empty model");
        NcMat4 world = nc_get_model_node_transform((NcModel){0}, 0);
        check(close_f(world.m[0], 1.0f, 1e-6f) && close_f(world.m[15], 1.0f, 1e-6f),
              "node transform of empty model is identity");
        nc_reset_model_pose((NcModel){0});
        check(true, "reset pose without scene is safe");
        nc_unload_model((NcModel){0});
        check(true, "unload empty model is safe");
    }

    check(nc_open_window(256, 256, "nocturne model tests"), "window opens");
    nc_set_target_fps(0);

    // --- mesh upload, update, bounds and frustum APIs ---
    {
        check(!nc_upload_mesh(NULL, 4, quad_indices, 6).vbo, "upload NULL vertices rejected");
        check(!nc_upload_mesh(quad_verts, 4, NULL, 6).vbo, "upload NULL indices rejected");
        check(!nc_upload_mesh(quad_verts, 0, quad_indices, 6).vbo, "zero count rejected");
        check(!nc_upload_mesh(quad_verts, 4, quad_indices, 4).vbo, "non-multiple-of-3 indices");
        unsigned int bad[6] = { 0, 1, 2, 0, 2, 99 };
        check(!nc_upload_mesh(quad_verts, 4, bad, 6).vbo, "out-of-range index rejected");
        check(!nc_mesh_decimate(quad_verts, 4, bad, 6, 0.25f).vbo, "invalid LOD index rejected");
        NcMesh lod = nc_mesh_decimate(quad_verts, 4, quad_indices, 6, 0.25f);
        check(lod.vbo && lod.index_count == 6 && lod.bounds.min.y == 0 && lod.bounds.max.y == 0 &&
              lod.bounds.min.x == -1 && lod.bounds.max.x == 1, "LOD grid preserves centered plane");
        nc_unload_mesh(lod);

        NcMesh mesh = nc_upload_mesh(quad_verts, 4, quad_indices, 6);
        check(mesh.vbo != 0 && mesh.ibo != 0, "mesh uploads");
        check(mesh.vertex_count == 4 && mesh.index_count == 6, "mesh counts stored");
        check(close_f(mesh.bounds.min.x, -1, 1e-6f) && close_f(mesh.bounds.max.x, 1, 1e-6f) &&
              close_f(mesh.bounds.min.y, 0, 1e-6f) && close_f(mesh.bounds.max.z, 1, 1e-6f),
              "local bounds computed");

        check(!nc_update_mesh_vertices(NULL, quad_verts, 4), "update NULL mesh");
        check(!nc_update_mesh_vertices(&mesh, NULL, 4), "update NULL vertices");
        check(!nc_update_mesh_vertices(&mesh, quad_verts, 3), "count mismatch rejected");
        NcVertex3D moved[4];
        memcpy(moved, quad_verts, sizeof(moved));
        for (int i = 0; i < 4; i++)
            moved[i].y = 5;
        check(nc_update_mesh_vertices(&mesh, moved, 4), "same-size vertex update works");
        check(close_f(mesh.bounds.min.y, 5, 1e-6f) && close_f(mesh.bounds.max.y, 5, 1e-6f),
              "bounds recomputed after update");
        check(nc_update_mesh_vertices(&mesh, quad_verts, 4), "update back to rest");
        nc_unload_mesh(mesh);
        check(true, "mesh unload");

        // transform_bounds: translate +2 on Y, scale 2 on X.
        NcBounds3 b = { { -1, 0, -1 }, { 1, 0, 1 } };
        NcMat4 t = nc_mat4_translate(0, 2, 0);
        NcBounds3 moved_b = nc_transform_bounds(b, t);
        check(close_f(moved_b.min.y, 2, 1e-5f) && close_f(moved_b.max.y, 2, 1e-5f),
              "translated bounds follow");
        NcMat4 s = nc_mat4_scale(2, 1, 1);
        NcBounds3 scaled_b = nc_transform_bounds(b, s);
        check(close_f(scaled_b.min.x, -2, 1e-5f) && close_f(scaled_b.max.x, 2, 1e-5f),
              "scaled bounds follow");

        // frustum: a bounds at the origin is inside a front view; far away it is not.
        NcCamera3D cam = front_camera();
        NcMat4 vp = nc_mat4_multiply(nc_mat4_perspective(cam.fov_y, 1.0f, 0.1f, 100.0f),
                                      nc_mat4_look_at(cam.position, cam.target, cam.up));
        check(nc_bounds_in_frustum(b, vp), "origin bounds visible");
        NcBounds3 faraway = { { 500, 500, 500 }, { 501, 501, 501 } };
        check(!nc_bounds_in_frustum(faraway, vp), "far bounds rejected");
        NcBounds3 behind = { { 0, 0, 60 }, { 1, 1, 61 } };
        check(!nc_bounds_in_frustum(behind, vp), "bounds behind camera rejected");
    }

    // --- normals and tangents ---
    {
        NcVertex3D v[4];
        memcpy(v, quad_verts, sizeof(v));
        // Wipe normals to prove generation rebuilds them.
        for (int i = 0; i < 4; i++)
            v[i].ny = 0;
        check(nc_generate_normals(v, 4, quad_indices, 6), "normals generated");
        bool all_down = true;
        for (int i = 0; i < 4; i++)
            all_down = all_down && close_f(v[i].ny, -1, 1e-4f) && close_f(v[i].nx, 0, 1e-4f);
        check(all_down, "flat quad normals follow the winding");
        check(!nc_generate_normals(NULL, 4, quad_indices, 6), "normals NULL vertices rejected");
        unsigned int bad[6] = { 0, 1, 2, 0, 2, 9 };
        check(!nc_generate_normals(v, 4, bad, 6), "normals bad indices rejected");

        NcVec4 tangents[4];
        check(nc_generate_tangents(v, 4, quad_indices, 6, tangents), "tangents generated");
        check(close_f(tangents[0].x, 1, 1e-4f) && close_f(tangents[0].w, 1, 1e-4f),
              "quad tangent along +U");
        check(!nc_generate_tangents(v, 4, quad_indices, 6, NULL), "tangents NULL output");
    }

    // --- OBJ/MTL loading ---
    {
        write_obj_fixture(NC_TEST_DIR "nocturne_model.obj",
                          NC_TEST_DIR "pyramid.mtl",
                          NC_TEST_DIR "nocturne_model.png");
        NcModel model = nc_load_model(NC_TEST_DIR "nocturne_model.obj");
        check(model.mesh_count == 2 && model.meshes[0].vbo, "obj with 2 material groups loads");
        check(model.mesh_textures != NULL, "obj mesh_textures allocated for named groups");
        check(model.mesh_textures[1].id == 0, "missing map_Kd leaves texture empty");

        // Vertex colors picked up Kd per group.
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        {
            NcCamera3D cam = front_camera();
            nc_begin_mode3d(cam);
            nc_set_ambient_light(NC_COLOR(255, 255, 255, 255));
            nc_draw_model(model, (NcVec3){ 0, 0, 0 }, 1.0f, NC_WHITE);
            nc_end_mode3d();
        }
        nc_end_drawing();
        NcImage s = nc_load_image_from_screen();
        bool saw_red = false, saw_blue = false;
        for (int i = 0; i < s.width * s.height; i++)
        {
            if (s.pixels[i].r > 180 && s.pixels[i].g < 100)
                saw_red = true;
            if (s.pixels[i].b > 100 && s.pixels[i].r < 100 && s.pixels[i].g < 100)
                saw_blue = true;
        }
        check(saw_red, "Kd red group renders red");
        check(saw_blue, "Kd blue group renders blue");
        nc_unload_image(s);
        nc_unload_model(model);
        remove(NC_TEST_DIR "nocturne_model.obj");
        remove(NC_TEST_DIR "pyramid.mtl");
    }

    // --- nc_load_mesh_from_obj ---
    {
        FILE *f = fopen(NC_TEST_DIR "nocturne_quad.obj", "w");
        if (f)
        {
            fprintf(f,
                    "v -1 0 -1\nv 1 0 -1\nv 1 0 1\nv -1 0 1\n"
                    "vn 0 1 0\n"
                    "f 1//1 2//1 3//1\nf 1//1 3//1 4//1\n");
            fclose(f);
        }
        NcMesh mesh = nc_load_mesh_from_obj(NC_TEST_DIR "nocturne_quad.obj");
        check(mesh.vbo != 0 && mesh.vertex_count == 6 && mesh.index_count == 6,
              "obj mesh loads (one vertex per face corner)");
        check(close_f(mesh.bounds.min.x, -1, 1e-5f), "obj mesh bounds computed");
        nc_unload_mesh(mesh);
        remove(NC_TEST_DIR "nocturne_quad.obj");
        check(nc_load_mesh_from_obj("/nonexistent.obj").vbo == 0, "missing obj mesh empty");
    }

    // --- glTF from memory: structure, sampling, rendering ---
    {
        NcModel model = nc_load_gltf_from_memory(gltf_json, sizeof gltf_json - 1);
        check(model.mesh_count == 1 && model.meshes[0].vbo != 0, "gltf from memory loads");
        check(model.meshes[0].vertex_count == 4 && model.meshes[0].index_count == 6,
              "gltf quad counts");
        check(nc_get_model_node_count(model) == 1, "gltf node count");
        check(strcmp(nc_get_model_node_name(model, 0), "Quad") == 0, "gltf node name");
        check(nc_get_model_node_parent(model, 0) == -1, "root node has no parent");
        NcMat4 world = nc_get_model_node_transform(model, 0);
        check(close_f(world.m[12], 0, 1e-5f) && close_f(world.m[13], 0, 1e-5f),
              "node transform is rest translation");
        check(nc_get_model_animation_count(model) == 1, "one clip present");
        check(strcmp(nc_get_model_animation_name(model, 0), "Slide") == 0, "clip name");
        check(close_f(nc_get_model_animation_duration(model, 0), 1.0f, 1e-5f),
              "clip duration is the last key time");
        check(nc_get_model_camera_count(model) == 0, "no cameras in scene");

        // sampling: at t=0.5 the translation is exactly the middle key.
        check(nc_sample_model_animation(model, 0, 0.5f, false), "sample succeeds");
        world = nc_get_model_node_transform(model, 0);
        check(close_f(world.m[12], 1.0f, 1e-4f) && close_f(world.m[13], 0.25f, 1e-4f),
              "sampled pose at t=0.5 matches keys");
        // interpolation between keys
        check(nc_sample_model_animation(model, 0, 0.25f, false), "sample quarter");
        world = nc_get_model_node_transform(model, 0);
        check(close_f(world.m[12], 0.5f, 1e-4f) && close_f(world.m[13], 0.125f, 1e-4f),
              "linear interpolation between keys");
        // clamped past the end when not looping
        check(nc_sample_model_animation(model, 0, 5.0f, false), "sample past end");
        world = nc_get_model_node_transform(model, 0);
        check(close_f(world.m[12], 2.0f, 1e-4f), "non-loop clamps to last key");
        // loop wraps modulo duration
        check(nc_sample_model_animation(model, 0, 1.25f, true), "sample wrapped");
        world = nc_get_model_node_transform(model, 0);
        check(close_f(world.m[12], 0.5f, 1e-4f) && close_f(world.m[13], 0.125f, 1e-4f),
              "loop wraps to t=0.25 pose");
        // a bad clip index or NaN time fails cleanly
        check(!nc_sample_model_animation(model, 5, 0, false), "bad clip rejected");
        check(!nc_sample_model_animation(model, 0, (float)NAN, false), "NaN time rejected");
        nc_reset_model_pose(model);
        check(true, "pose reset is a safe no-op return");
        world = nc_get_model_node_transform(model, 0);
        check(close_f(world.m[12], 0, 1e-5f) && close_f(world.m[13], 0, 1e-5f),
              "reset restores bind pose");

        // blend: 25% of clip 0 at t=1 into itself at t=0.
        check(nc_blend_model_animations(model, 0, 1.0f, 0, 0.0f, 0.25f, false),
              "blend succeeds");
        world = nc_get_model_node_transform(model, 0);
        check(close_f(world.m[12], 1.5f, 1e-3f), "blend is a weighted pose");
        nc_reset_model_pose(model);

        // rendering: draw at bind pose, quad is white under ambient light.
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        {
            NcCamera3D cam = front_camera();
            cam.position = nc_vec3(0, 3, 4);
            cam.target = nc_vec3(0, 0, 0);
            nc_begin_mode3d(cam);
            nc_set_ambient_light(NC_COLOR(255, 255, 255, 255));
            nc_draw_model(model, (NcVec3){ 0, 0, 0 }, 1.0f, NC_LIME);
            nc_end_mode3d();
        }
        nc_end_drawing();
        NcImage s = nc_load_image_from_screen();
        check(pixel_is(s, s.width / 2, s.height / 2, NC_LIME, 20), "gltf quad renders tinted");
        nc_unload_image(s);
        nc_unload_model(model);
    }

    // --- GLB from memory ---
    {
        int bytes = 0;
        unsigned char *glb = build_glb(&bytes);
        check(glb != NULL, "glb fixture built");
        NcModel model = nc_load_gltf_from_memory(glb, bytes);
        check(model.mesh_count == 1 && model.meshes[0].vbo != 0, "glb from memory loads");
        check(nc_get_model_animation_count(model) == 1, "glb clip present");
        check(close_f(nc_get_model_animation_duration(model, 0), 1.0f, 1e-5f),
              "glb clip duration");
        check(nc_sample_model_animation(model, 0, 0.5f, false), "glb sample works");
        NcMat4 world = nc_get_model_node_transform(model, 0);
        check(close_f(world.m[12], 1.0f, 1e-4f) && close_f(world.m[13], 0.25f, 1e-4f),
              "glb sampled pose matches");

        nc_begin_drawing();
        nc_clear(NC_BLACK);
        {
            NcCamera3D cam = front_camera();
            cam.position = nc_vec3(0, 3, 4);
            cam.target = nc_vec3(0, 0, 0);
            nc_begin_mode3d(cam);
            nc_set_ambient_light(NC_COLOR(255, 255, 255, 255));
            nc_draw_model(model, (NcVec3){ 0, 0, 0 }, 1.0f, NC_ORANGE);
            nc_end_mode3d();
        }
        nc_end_drawing();
        NcImage s = nc_load_image_from_screen();
        check(pixel_is(s, s.width / 2, s.height / 2, NC_ORANGE, 20), "glb quad renders tinted");
        nc_unload_image(s);
        nc_unload_model(model);
        free(glb);

        // a truncated GLB must fail cleanly, not crash
        check(!nc_load_gltf_from_memory(gltf_json, 10).mesh_count, "truncated input rejected");
    }

    // --- glTF from file (external .gltf path) ---
    {
        write_gltf_file(NC_TEST_DIR "nocturne_model.gltf");
        NcModel model = nc_load_model(NC_TEST_DIR "nocturne_model.gltf");
        check(model.mesh_count == 1 && model.meshes[0].vbo != 0, "gltf file loads via nc_load_model");
        check(nc_get_model_animation_count(model) == 1, "gltf file has the clip");
        nc_unload_model(model);
        remove(NC_TEST_DIR "nocturne_model.gltf");
        check(!nc_load_model(NC_TEST_DIR "missing.gltf").mesh_count, "missing gltf file empty");
    }

    // --- shipped example assets stay loadable ---
    {
        NcModel iqm = nc_load_model("examples/assets/test.iqm");
        check(iqm.mesh_count == 2 && iqm.meshes[0].vertex_count == 4 &&
              iqm.meshes[0].index_count == 12 && iqm.meshes[1].vertex_count == 4 &&
              iqm.meshes[1].index_count == 6, "IQM loads both tetrahedron and plate");
        nc_unload_model(iqm);
        NcModel quad = nc_load_model("examples/assets/quad_strip.gltf");
        check(quad.mesh_count == 1 && nc_get_model_animation_count(quad) == 1,
              "examples/assets/quad_strip.gltf loads");
        nc_unload_model(quad);
        NcModel binary = nc_load_model("examples/assets/quad_strip.glb");
        check(binary.mesh_count == 1 && nc_get_model_animation_count(binary) == 1,
              "examples/assets/quad_strip.glb loads");
        nc_unload_model(binary);
        NcModel pyramid = nc_load_model("examples/assets/pyramid.obj");
        check(pyramid.mesh_count == 2, "examples/assets/pyramid.obj loads two groups");
        nc_unload_model(pyramid);
    }

    // --- animation player: playback, loop, finish, fade, root motion ---
    {
        NcModel model = nc_load_gltf_from_memory(gltf_json, sizeof gltf_json - 1);
        NcModelPlayer player = {0};
        check(!nc_play_model_clip(model, NULL, 0, true, 0, -1), "play with NULL player");
        check(!nc_play_model_clip(model, &player, 9, true, 0, -1), "play bad clip");
        check(!nc_play_model_clip(model, &player, 0, true, 0, 99), "play bad root node");
        check(nc_play_model_clip(model, &player, 0, false, 0, -1), "play clip");
        check(player.playing && !player.loop && player.clip == 0, "player state set");

        check(nc_update_model_player(model, &player, 0.25f), "advance 0.25s");
        NcMat4 world = nc_get_model_node_transform(model, 0);
        check(close_f(world.m[12], 0.5f, 1e-4f), "player pose advances");
        check(nc_update_model_player(model, &player, 1.0f), "advance past end");
        check(player.finished, "one-shot finishes");
        world = nc_get_model_node_transform(model, 0);
        check(close_f(world.m[12], 2.0f, 1e-4f), "final pose at last key");
        check(!nc_update_model_player(model, &player, -1), "negative dt rejected");
        check(nc_update_model_player(model, &player, (float)NAN) == false, "NaN dt rejected");

        // looping playback
        NcModelPlayer looper = {0};
        check(nc_play_model_clip(model, &looper, 0, true, 0, -1), "play looping");
        check(nc_update_model_player(model, &looper, 1.5f), "advance 1.5s");
        check(!looper.finished && looper.time == 0.5f, "loop time wrapped");
        NcMat4 w2 = nc_get_model_node_transform(model, 0);
        check(close_f(w2.m[12], 1.0f, 1e-4f), "loop pose at t=0.5");

        // root motion extraction: node 0 is the root.
        NcModelPlayer rooted = {0};
        check(nc_play_model_clip(model, &rooted, 0, true, 0, 0), "play with root node");
        check(nc_update_model_player(model, &rooted, 0.5f), "advance rooted");
        check(close_f(rooted.root_delta.x, 1.0f, 1e-3f) &&
              close_f(rooted.root_delta.y, 0.25f, 1e-3f),
              "root delta equals motion");
        // with the root consumed, the node's own translation stays at bind.
        NcMat4 pose2 = nc_get_model_node_transform(model, 0);
        check(close_f(pose2.m[12], 0, 1e-4f),
              "root motion removed from pose when consumed");

        // crossfade: start a fade mid-clip, the blend fades in.
        NcModelPlayer fader = {0};
        check(nc_play_model_clip(model, &fader, 0, true, 0, -1), "play for fade");
        check(nc_update_model_player(model, &fader, 0.5f), "advance to 0.5");
        check(nc_play_model_clip(model, &fader, 0, true, 0.2f, -1), "re-play with fade");
        check(fader.previous == 0 && close_f(fader.previous_time, 0.5f, 1e-5f) &&
              close_f(fader.fade_duration, 0.2f, 1e-6f), "fade state recorded");
        check(nc_update_model_player(model, &fader, 0.1f), "fade advances");
        check(fader.fade_time == 0.1f, "fade clock advances");
        check(nc_update_model_player(model, &fader, 0.1f), "fade completes");
        check(fader.previous == -1, "previous cleared when fade completes");

        // a finished player reports the final pose and stops
        NcModelPlayer once = {0};
        check(nc_play_model_clip(model, &once, 0, false, 0, -1), "play one-shot");
        check(nc_update_model_player(model, &once, 2.0f), "advance beyond duration");
        check(once.finished && once.time == 1.0f, "one-shot clamps at duration");

        nc_unload_model(model);
    }

    // --- state machine ---
    {
        NcModel model = nc_load_gltf_from_memory(gltf_json, sizeof gltf_json - 1);
        enum { IDLE = 0, MOVE = 1 };
        enum { GO = 1 };
        NcModelState states[2] = { {0, true}, {0, false} };
        NcModelTransition rules[] = {
            { IDLE, MOVE, GO, 0, 0, 0.05f, 0 },
            { MOVE, IDLE, 0, GO, 0, 0.05f, 0 }
        };
        NcModelMachine machine;
        check(!nc_start_model_machine(model, NULL, states, 2, rules, 2, IDLE, -1),
              "start with NULL machine");
        check(!nc_start_model_machine(model, &machine, NULL, 2, rules, 2, IDLE, -1),
              "start with NULL states");
        check(!nc_start_model_machine(model, &machine, states, 2, rules, 2, 9, -1),
              "bad initial state");
        check(nc_start_model_machine(model, &machine, states, 2, rules, 2, IDLE, -1),
              "machine starts");

        check(machine.state == IDLE && machine.player.playing, "initial state playing");
        check(nc_update_model_machine(model, &machine, 0, 0.1f), "update idle");
        check(machine.state == IDLE, "no input stays idle");

        // required bits must be present
        check(nc_update_model_machine(model, &machine, GO, 0.0f), "update with input");
        check(machine.state == MOVE, "input triggers transition");
        check(nc_update_model_machine(model, &machine, GO, 0.0f), "update in MOVE");
        // MOVE -> IDLE needs GO to be clear (forbidden), so MOVE is kept
        check(machine.state == MOVE, "forbidden input blocks transition");
        check(nc_update_model_machine(model, &machine, 0, 0.0f), "update with GO clear");
        check(machine.state == IDLE, "clear input returns to idle");

        // on_finish: a non-looping state waits for clip completion
        NcModelState states2[2] = { {0, true}, {0, false} };
        NcModelTransition rules2[] = {
            { IDLE, MOVE, GO, 0, 0, 0, 0 },
            { MOVE, IDLE, 0, 0, 0, 0, 1 }
        };
        NcModelMachine m2;
        check(nc_start_model_machine(model, &m2, states2, 2, rules2, 2, IDLE, -1),
              "finish machine starts");
        check(nc_update_model_machine(model, &m2, GO, 0.0f), "jump to MOVE");
        check(m2.state == MOVE, "in MOVE state");
        check(nc_update_model_machine(model, &m2, 0, 0.5f), "halfway through MOVE");
        check(m2.state == MOVE, "on_finish waits mid-clip");
        check(nc_update_model_machine(model, &m2, 0, 0.6f), "clip time runs out");
        // rules are evaluated before the player advances, so the finish flag
        // is only visible to the next update
        check(nc_update_model_machine(model, &m2, 0, 0.0f), "update sees the finish flag");
        check(m2.state == IDLE, "on_finish fires at completion");

        // minimum_time blocks early transitions
        NcModelTransition rules3[] = {
            { IDLE, MOVE, GO, 0, 1.0f, 0, 0 },
            { MOVE, IDLE, 0, 0, 0, 0, 1 }
        };
        NcModelMachine m3;
        check(nc_start_model_machine(model, &m3, states2, 2, rules3, 2, IDLE, -1),
              "min-time machine starts");
        check(nc_update_model_machine(model, &m3, GO, 0.2f), "input too early");
        check(m3.state == IDLE, "minimum_time holds the state");
        check(nc_update_model_machine(model, &m3, GO, 1.0f), "still held (elapsed lags a frame)");
        check(nc_update_model_machine(model, &m3, GO, 0.1f), "input late enough");
        check(m3.state == MOVE, "minimum_time passes after the delay");

        // invalid machines fail cleanly
        NcModelMachine junk = {0};
        check(!nc_update_model_machine(model, &junk, 0, 0.1f), "machine without scene rejected");
        check(!nc_update_model_machine(model, NULL, 0, 0.1f), "NULL machine rejected");
        check(!nc_update_model_machine(model, &machine, 0, -1), "negative dt rejected");

        nc_unload_model(model);
    }

    // --- unload is safe to call twice and after close ---
    {
        NcModel model = nc_load_gltf_from_memory(gltf_json, sizeof gltf_json - 1);
        check(model.mesh_count == 1, "model for unload checks");
        nc_unload_model(model);
        nc_unload_model(model);
        check(true, "double unload is safe");
    }

    nc_close_window();

    // --- calls after close are safe no-ops ---
    {
        NcModel model = nc_load_gltf_from_memory(gltf_json, sizeof gltf_json - 1);
        check(model.mesh_count == 0, "gltf load after close is empty");
        check(nc_upload_mesh(quad_verts, 4, quad_indices, 6).vbo == 0,
              "mesh upload after close is empty");
        NcMesh mesh = {0};
        check(!nc_update_mesh_vertices(&mesh, quad_verts, 4), "mesh update after close no-op");
        check(!nc_load_mesh_from_obj(NC_TEST_DIR "x.obj").vbo, "obj load after close empty");
        nc_unload_mesh((NcMesh){0});
        nc_unload_model(model);
        check(true, "model calls after close are safe");
    }

    printf(failures == 0 ? "MODEL TESTS PASSED\n" : "MODEL TESTS FAILED (%d)\n", failures);
    return (failures == 0) ? 0 : 1;
}
