// Tiled maps, animated tiles, normal-mapped sprites and text layout.
#include "nocturne.h"
#include "example_assets.h"
#include <math.h>

int main(EXAMPLE_ARGS)
{
    if (!nc_open_window(800,480,"Nocturne / Island"))
        return 1;
    NcTileMap *map = nc_load_tilemap(EXAMPLE_ASSET("island.tmx"));
    NcFont fonts[3];
    int cps[] = {65,0x1f31f};
    fonts[0] = nc_load_msdf_font(EXAMPLE_ASSET("diamond.json"), EXAMPLE_ASSET("diamond.png"));
    fonts[1] = nc_load_sdf_font(EXAMPLE_ASSET("peaks.ttf"),48,cps,2);
    fonts[2] = nc_load_font_default();
    NcTextSpan caption[] = {{"◆ ",46,NC_SKYBLUE},{"A 🌟 ",40,NC_ORANGE},{"Tiled island",26,NC_WHITE}};
    NcTextSpan greeting = {"مرحبا    नमस्ते    Hello 🌍",26,NC_WHITE};
    NcTexture title = nc_shape_text(&greeting,1,"Sans",760,NC_TEXT_CENTER);
    NcTexture base = nc_load_texture(EXAMPLE_ASSET("shell.png"));
    NcImage normals = nc_gen_image_color(64,64,NC_BLACK);
    if (!map || !normals.pixels || !base.id || !fonts[0].texture.id || !fonts[1].texture.id)
        return 1;
    for (int y = 0; y < 64; y++)
        for (int x = 0; x < 64; x++)
        {
            float u = (x-32)/32.f, v = (y-32)/32.f;
            normals.pixels[64*y+x] = NC_COLOR(128+127*u,128+127*v,128+127*sqrtf(fmaxf(0,1-u*u-v*v)),255);
        }
    NcTexture bump = nc_load_texture_from_image(normals);
    nc_unload_image(normals);
    nc_set_target_fps(60);
    while (!nc_window_should_close())
    {
        nc_update_tilemap(map,nc_get_frame_time());
        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);
        nc_draw_rich_text(caption,3,(NcTextStyle){fonts,3,800,4,NC_TEXT_CENTER},nc_vec2(0,25));
        NcCamera2D camera = {.offset={68,130},.zoom=5};
        nc_begin_mode2d(camera);
        NcRect visible = {0,0,64,48};
        nc_draw_tilemap(map,&visible);
        nc_end_mode2d();
        NcVec2 cursor = nc_screen_to_world2d(camera,nc_get_mouse_position());
        bool solid = nc_tilemap_collides(map,0,(NcRect){cursor.x,cursor.y,1,1});
        nc_draw_text(68,390,solid ? NC_ORANGE : NC_WHITE,"Hover a tile   /   %s",solid ? "solid" : "clear");
        NcSpriteLight light = {{8+10*cosf((float)nc_get_time()),5,9},34,NC_WHITE};
        nc_draw_lit_sprite(base,bump,(NcRect){484,130,220,220},NC_COLOR(60,55,80,255),&light,1);
        if (title.id)
            nc_draw_texture(title,20,427,NC_WHITE);
        nc_end_drawing();
    }
    nc_unload_tilemap(map);
    nc_unload_font(fonts[0]);
    nc_unload_font(fonts[1]);
    nc_unload_texture(title);
    nc_unload_texture(base);
    nc_unload_texture(bump);
    nc_close_window();
    return 0;
}
