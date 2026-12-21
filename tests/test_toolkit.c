// End-to-end Phase 5/6 coverage, including GPU output on each renderer.
#include "nocturne.h"
#include <stdio.h>
#include <string.h>
#include <stdlib.h>

static int failures;
static void check(bool ok, const char *name)
{
    printf("  %s  %s\n",ok ? "ok" : "FAIL",name);
    failures += !ok;
}

static int bright(NcImage img, int lo, int hi)
{
    int n = 0;
    if (img.pixels)
        for (int y = 0; y < img.height; y++)
            for (int x = lo; x < hi && x < img.width; x++)
                n += img.pixels[y*img.width+x].r > 120;
    return n;
}

static void text_checks(void)
{
    int cps[] = {65,0x1f31f};
    NcFont fonts[] = {nc_load_msdf_font("examples/assets/diamond.json","examples/assets/diamond.png"),
                      nc_load_sdf_font("examples/assets/peaks.ttf",40,cps,2),nc_load_font_default()};
    check(fonts[0].mode == NC_FONT_MSDF && fonts[0].glyph_count == 1,"MSDF atlas and metrics");
    check(fonts[1].mode == NC_FONT_SDF && fonts[1].glyph_count == 2,"SDF supplementary glyph");
    NcTextSpan spans[] = {{"◆",40,NC_WHITE},{"🌟",40,NC_WHITE},{"mix",18,NC_WHITE}};
    NcTextStyle style = {fonts,3,128,3,NC_TEXT_LEFT};
    NcVec2 measured = nc_measure_rich_text(spans,3,style);
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    NcVec2 drawn = nc_draw_rich_text(spans,3,style,(NcVec2){0});
    NcImage s = nc_load_image_from_screen();
    check(measured.x == drawn.x && drawn.y == 40 && measured.x > 70,"fallback and shared layout");
    check(bright(s,0,40) > 80 && bright(s,0,40) < 1200,"MSDF coverage");
    check(bright(s,40,72) > 20,"SDF coverage");
    check(bright(s,72,128) > 5,"bitmap fallback");
    nc_unload_image(s);
    style.width = 48;
    style.align = NC_TEXT_RIGHT;
    check(nc_measure_rich_text(spans,3,style).y > 80,"word and character wrapping");
    nc_end_drawing();
    if (nc_text_shaping_available())
    {
        NcTextSpan greeting = {"مرحبا नमस्ते 🌍",24,NC_WHITE};
        NcTexture shaped = nc_shape_text(&greeting,1,"Sans",120,NC_TEXT_CENTER);
        check(shaped.id && shaped.height >= 20,"complex shaping and emoji");
        nc_unload_texture(shaped);
    }
    nc_unload_font(fonts[0]);
    nc_unload_font(fonts[1]);
}

static void map_checks(const char *file)
{
    NcTileMap *m = nc_load_tilemap(file);
    check(m && nc_tilemap_layer_count(m) == 2,file);
    if (!m)
        return;
    check(nc_tile_gid(m,0,3,0) == 3 && !nc_tile_gid(m,0,-1,0),"Tiled flags and bounds");
    check(nc_tilemap_collides(m,0,(NcRect){1,2,2,2}) &&
          !nc_tilemap_collides(m,0,(NcRect){16,0,5,4}),"solid tile property");
    check(nc_tilemap_collides(m,0,(NcRect){33,1,1,1}) && !nc_tilemap_collides(m,0,(NcRect){44,1,1,1}) &&
          nc_tilemap_collides(m,0,(NcRect){62,1,1,1}),"tile collision rectangle and horizontal flip");
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    check(nc_draw_tilemap(m,NULL) == 8,"layer submission");
    NcImage shot = nc_load_image_from_screen();
    check(shot.pixels && shot.pixels[8*shot.width+24].r > 200,"first animation frame");
    nc_unload_image(shot);
    nc_update_tilemap(m,.3f);
    check(nc_draw_tilemap(m,&(NcRect){16,0,16,16}) == 1,"explicit viewport culling");
    shot = nc_load_image_from_screen();
    check(shot.pixels && shot.pixels[8*shot.width+24].b > 200,"timed tile animation");
    nc_unload_image(shot);
    nc_tilemap_layer(m,1)->visible = false;
    check(nc_draw_tilemap(m,NULL) == 6,"hidden layer");
    nc_begin_mode2d((NcCamera2D){.target={16,0},.zoom=8});
    check(nc_draw_tilemap(m,NULL) == 1,"automatic camera culling");
    nc_end_mode2d();
    nc_end_drawing();
    nc_unload_tilemap(m);
}

static NcTexture solid_texture(NcColor color)
{
    NcImage img = nc_gen_image_color(16,16,color);
    NcTexture tex = nc_load_texture_from_image(img);
    nc_unload_image(img);
    return tex;
}

static void scene_checks(void)
{
    NcModel fin = nc_load_model("examples/assets/fin.m3d");
    NcModel ascii = nc_load_model("examples/assets/fin.a3d");
    check(fin.mesh_count && fin.meshes[0].index_count == 3,"binary M3D");
    check(ascii.mesh_count && ascii.meshes[0].index_count == 3,"ASCII M3D");
    NcModel bot = nc_load_model("examples/assets/orbit.gltf");
    check(bot.mesh_count && nc_sample_model_animation(bot,0,.4f,true),"animated glTF character");
    NcMesh cube = nc_gen_mesh_cube();
    NcCamera3D cam = {{0,0,5},{0,0,0},{0,1,0},45,NC_CAMERA_PERSPECTIVE};
    NcRenderTexture rt = nc_load_render_texture(128,128);
    NcSceneNode nodes[3] = {0};
    nodes[0].parent = -1;
    nodes[0].local.transform = nc_mat4_translate(-100,0,0);
    nodes[1].local.mesh = nodes[2].local.mesh = cube;
    nodes[1].local.transform = nc_mat4_translate(100,0,0);
    nodes[2].local.transform = nc_mat4_identity();
    nodes[1].local.tint = nodes[2].local.tint = NC_WHITE;
    NcTexture white = solid_texture(NC_WHITE);
    NcTexture normals = solid_texture(NC_COLOR(128,128,255,255));
    NcSpriteLight light = {{8,8,2},24,NC_WHITE};
    nc_begin_drawing();
    nc_begin_texture_mode(rt);
    nc_clear(NC_WHITE);
    check(!nc_draw_ssao(rt,8,1),"SSAO feedback rejected");
    nc_begin_mode3d(cam);
    nc_set_light(0,(NcLight){0});
    nc_set_ambient_light(NC_WHITE);
    // White receiver just behind a white occluder. Only depth varies.
    nc_draw_cube(nc_vec3(0,0,-1),nc_vec3(12,12,.1f),NC_WHITE);
    check(nc_draw_scene_graph(nodes,3,20) == 1,"transformed hierarchy and frustum culling");
    nodes[0].hidden = true;
    check(nc_draw_scene_graph(nodes,3,20) == 0,"subtree visibility");
    nc_end_mode3d();
    nc_end_texture_mode();
    nc_clear(NC_BLACK);
    check(nc_draw_ssao(rt,10,2),"SSAO draw");
    NcImage ao = nc_load_image_from_screen();
    check(ao.pixels && ao.pixels[0].r > 200,"flat surface unaffected by SSAO");
    int dark = 0;
    if (ao.pixels)
        for (int i = 0; i < ao.width*ao.height; i++)
            dark += ao.pixels[i].r < 225;
    check(dark > 50 && dark < 3000,"SSAO darkens only the depth discontinuity");
    nc_unload_image(ao);
    nc_clear(NC_BLACK);
    check(nc_draw_lit_sprite(white,normals,(NcRect){0,0,128,128},NC_BLACK,&light,1),"lit sprite draw");
    NcImage lit = nc_load_image_from_screen();
    check(lit.pixels && lit.pixels[64*lit.width+64].r > lit.pixels[0].r + 80,"per-pixel normal lighting");
    nc_unload_image(lit);
    nc_end_drawing();
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    nc_begin_mode3d(cam);
    // Three cubes with identical geometry isolate map and environment changes.
    NcTexture orm = solid_texture(NC_COLOR(0,128,0,255));
    NcImage faces[6];
    for (int i = 0; i < 6; i++)
        faces[i] = nc_gen_image_color(8,8,NC_COLOR(0,255,0,255));
    NcCubemap env = nc_load_cubemap(faces);
    for (int i = 0; i < 6; i++)
        nc_unload_image(faces[i]);
    NcMaterialMaps maps = {.normal=normals,.orm=orm,.emissive=white,
                           .emissive_factor=NC_COLOR(230,0,0,255)};
    nc_set_material_maps(&maps);
    nc_draw_mesh(cube,nc_mat4_translate(-1.3f,0,0),white,NC_WHITE);
    nc_set_material_maps(NULL);
    nc_set_ambient_light(NC_BLACK);
    nc_draw_mesh(cube,nc_mat4_identity(),white,NC_WHITE);
    nc_set_ibl(env,1);
    nc_draw_mesh(cube,nc_mat4_translate(1.3f,0,0),white,NC_WHITE);
    nc_set_ibl((NcCubemap){0},0);
    nc_end_mode3d();
    NcImage sample = nc_load_image_from_screen();
    if (sample.pixels)
    {
        NcColor *row = sample.pixels + sample.height/2 * sample.width;
        check(row[24].r > 190 && row[24].g < 10,"emissive and ORM maps");
        check(row[64].g < 10 && row[104].g > 60 && row[104].r < 10,"cubemap IBL");
    }
    else
        check(false,"material readback");
    nc_unload_image(sample);
    nc_unload_texture(orm);
    nc_unload_cubemap(env);
    nc_end_drawing();
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    nc_begin_mode3d(cam);
    NcVec3 dir = {0,-1,-1};
    nc_set_light(0,nc_make_directional_light(dir,NC_WHITE));
    bool ok = nc_begin_cascaded_shadow_pass(dir,nc_vec3(0,0,0),6,&cam,3);
    int tiles = 0;
    if (ok)
    {
        do
        {
            nc_draw_mesh(cube,nc_mat4_identity(),(NcTexture){0},NC_WHITE);
            tiles++;
        } while (tiles < 5 && nc_next_shadow_cascade());
        nc_end_shadow_pass(.75f);
    }
    check(tiles == 3 && nc_shadow_map_size() > 0,"three shadow cascades");
    nc_draw_model(bot,nc_vec3(0,-1,0),1,NC_WHITE);
    nc_end_mode3d();
    nc_end_drawing();

    // Reuse the atlas after a transparent 2D draw. If the shadow pass
    // leaves unit 2 active, the caster samples this stale alpha and vanishes.
    NcTexture clear = solid_texture(NC_COLOR(255,255,255,0));
    NcCamera3D top = {{0,6,0},{0,0,0},{0,0,-1},45,NC_CAMERA_PERSPECTIVE};
    dir = nc_vec3(0,-1,0);
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    nc_draw_texture(clear,0,0,NC_WHITE);
    nc_begin_mode3d(top);
    nc_set_light(0,nc_make_directional_light(dir,NC_WHITE));
    nc_set_ambient_light(NC_COLOR(32,32,32,255));
    if (nc_begin_cascaded_shadow_pass(dir,top.target,6,&top,3))
    {
        do {
            nc_draw_mesh(cube,nc_mat4_translate(0,1,0),(NcTexture){0},NC_WHITE);
        } while (nc_next_shadow_cascade());
        nc_end_shadow_pass(.9f);
    }
    // Draw only the receiver, so a dark center cannot be the cube itself.
    nc_draw_plane(top.target,(NcVec2){10,10},NC_WHITE);
    nc_end_mode3d();
    NcImage shadow = nc_load_image_from_screen();
    bool solid = shadow.pixels && shadow.width >= 32 && shadow.height >= 32;
    if (solid)
    {
        int center = (shadow.height/2)*shadow.width + shadow.width/2;
        int lit_red = shadow.pixels[center + shadow.width/3].r;
        for (int y = -5; y <= 5; ++y)
            for (int x = -5; x <= 5; ++x)
                solid &= shadow.pixels[center + y*shadow.width + x].r + 80 < lit_red;
    }
    check(solid,"opaque caster produces a solid shadow after transparent HUD");
    nc_unload_image(shadow);
    nc_end_drawing();
    nc_unload_texture(clear);
    nc_unload_texture(normals);
    nc_unload_texture(white);
    nc_unload_render_texture(rt);
    nc_unload_mesh(cube);
    nc_unload_model(bot);
    nc_unload_model(ascii);
    nc_unload_model(fin);
}

int main(void)
{
    char bytes[5];
    int cp;
    check(nc_utf8_encode(0x10ffff,bytes) == 4 && nc_utf8_decode(bytes,4,&cp) == 4 && cp == 0x10ffff,
          "Unicode maximum");
    check(!nc_utf8_encode(0xd800,bytes) && !nc_utf8_valid("\xed\xa0\x80") &&
          !nc_utf8_valid("\xc0\x80") && !nc_utf8_valid("\xf4\x90\x80\x80"),"invalid scalars and overlong text");
    check(nc_utf8_decode("\xf0\x90",2,&cp) == 1 && cp == 0xfffd,"truncated UTF-8");
    check(nc_utf8_length("Aé🌟") == 3 && nc_utf8_valid("日本語"),"mixed UTF-8");
    if (!nc_open_window(128,128,"Nocturne toolkit tests"))
        return 1;
    nc_set_target_fps(0);
    text_checks();
    map_checks("examples/assets/island.tmj");
    map_checks("examples/assets/island.tmx");
    scene_checks();
    nc_close_window();
    return failures ? 1 : 0;
}
