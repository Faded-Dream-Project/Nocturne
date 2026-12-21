// A textured animated glTF robot, a pair of Model 3D fins and a shadow receiver.
#include "nocturne.h"
#include "example_assets.h"

int main(EXAMPLE_ARGS)
{
    if (!nc_open_window(900, 600, "Nocturne / Orbit"))
        return 1;
    NcModel bot = nc_load_model(EXAMPLE_ASSET("orbit.gltf"));
    NcModel fin = nc_load_model(EXAMPLE_ASSET("fin.a3d"));
    NcMesh floor_mesh = nc_gen_mesh_plane(1);
    NcRenderTexture scene = nc_load_render_texture(900,600);
    NcModelPlayer player = {0};
    if (!fin.mesh_count || !scene.id || !nc_play_model_clip(bot,&player,0,true,0,-1))
        return 1;
    NcCamera3D camera = {{3,2.7f,6},{0,1.1f,0},{0,1,0},45,NC_CAMERA_PERSPECTIVE};
    NcVec3 sun = {-1,-2,-1};
    nc_set_light(0,nc_make_directional_light(sun,NC_WHITE));
    nc_set_ambient_light(NC_COLOR(96,108,140,255));
    NcSceneNode nodes[3] = {0};
    nodes[0].parent = -1;
    nodes[0].local.transform = nc_mat4_translate(0,0,-1);
    for (int i = 1; i <= 2; i++)
    {
        nodes[i].local.mesh = fin.meshes[0];
        nodes[i].local.transform = nc_mat4_translate(i == 1 ? -2 : 2,0,0);
        nodes[i].local.tint = NC_WHITE;
    }
    nc_set_target_fps(60);
    while (!nc_window_should_close())
    {
        nc_update_model_player(bot,&player,nc_get_frame_time());
        nc_begin_drawing();
        nc_begin_texture_mode(scene);
        nc_clear(NC_NOCTURNE);
        nc_begin_mode3d(camera);
        if (nc_begin_shadow_pass(sun,nc_vec3(0,1,0),5))
        {
            nc_draw_model(bot,nc_vec3(0,0,0),1,NC_WHITE);
            nc_end_shadow_pass(.85f);
        }
        nc_draw_mesh(floor_mesh,nc_mat4_scale(14,1,14),(NcTexture){0},NC_COLOR(119,132,161,255));
        nc_draw_model(bot,nc_vec3(0,0,0),1,NC_WHITE);
        nc_draw_scene_graph(nodes,3,25);
        nc_end_mode3d();
        nc_end_texture_mode();
        if (nc_key_down(NC_KEY_SPACE) || !nc_draw_ssao(scene,12,1.5f))
            nc_draw_texture(scene.texture,0,0,NC_WHITE);
        nc_draw_text(24,22,NC_WHITE,"Orbit    /    hold SPACE to disable SSAO");
        nc_end_drawing();
    }
    nc_unload_mesh(floor_mesh);
    nc_unload_model(bot);
    nc_unload_model(fin);
    nc_unload_render_texture(scene);
    nc_close_window();
    return 0;
}
