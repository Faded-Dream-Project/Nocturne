/* Two views of a little flying machine. All art is generated at startup. */
#include "nocturne.h"
#include <stddef.h>

static NcTexture make_sheet(void)
{
    NcImage image = nc_gen_image_color(64, 16, NC_TRANSPARENT);
    for (int y = 0; y < 16; y++)
        for (int x = 0; x < 16; x++)
        {
            for (int frame = 0; frame < 3; frame++)
            {
                NcColor color = NC_TRANSPARENT;
                if (y >= 5 && y <= 12 && x >= 2 && x <= 13)
                    color = NC_ORANGE;
                if (y >= 6 && y <= 9 && x >= 9 && x <= 13)
                    color = NC_NOCTURNE;
                if (y == 7 && x == 11)
                    color = NC_SKYBLUE;
                if (y >= 8 - frame*3 && y <= 10 && x >= 3 && x <= 6)
                    color = NC_WHITE;
                nc_image_draw_pixel(&image, frame*16 + x, y, color);
            }
            NcColor tile = y < 2 ? NC_SKYBLUE : NC_COLOR(39, 39, 75, 255);
            if (x == 0 || y == 15)
                tile = NC_NOCTURNE;
            nc_image_draw_pixel(&image, 48 + x, y, tile);
        }
    NcTexture texture = nc_load_texture_from_image(image);
    nc_unload_image(image);
    nc_set_texture_filter(texture, NC_FILTER_POINT);
    return texture;
}

static void turn(void *user)
{
    float *direction = user;
    *direction = -*direction;
}

static void flap(int frame, int event, void *user)
{
    (void)frame;
    (void)event;
    NcTween *lift = user;
    *lift = nc_make_tween(-9, 0, 0.32, NC_EASE_SINE_IN_OUT);
}

static void draw_world(NcTexture sheet, NcSprite sprite, NcVec2 pos, float direction)
{
    NcColor sky = NC_COLOR(65, 50, 119, 255);
    nc_draw_rectangle_gradient((NcRect){0, 0, 1200, 450}, NC_NOCTURNE, NC_NOCTURNE, sky, sky);
    NcVec2 hills[] = { {0, 320}, {230, 270}, {460, 315}, {680, 260}, {920, 320}, {1200, 245} };
    nc_draw_spline(hills, 6, 4, NC_VIOLET);
    nc_draw_bezier(nc_vec2(0, 350), nc_vec2(300, 180), nc_vec2(900, 410),
                   nc_vec2(1200, 320), 3, NC_SKYBLUE);
    nc_draw_texture_tiled(sheet, (NcRect){48, 0, 16, 16}, (NcRect){0, 365, 1200, 85},
                          nc_vec2(48, 48), NC_WHITE);
    nc_draw_sprite_ex(sprite, pos, nc_vec2(direction*4, 4), 0, NC_WHITE);
}

int main(void)
{
    nc_open_window(800, 450, "Nocturne - split screen");
    nc_set_target_fps(60);
    NcTexture sheet = make_sheet();
    NcAtlasFrame frames[] = {
        { "down", {0, 0, 16, 16}, {8, 8}, 0, 1 },
        { "mid", {16, 0, 16, 16}, {8, 8}, 0, 0 },
        { "up", {32, 0, 16, 16}, {8, 8}, 0.12f, 0 }
    };
    NcAnimation wings = nc_make_animation(nc_make_atlas(sheet, frames, 3), 0, 3, 12, NC_PLAY_PING_PONG);
    NcTween lift = {0};
    wings.on_frame = flap;
    wings.user = &lift;

    float x = 120, direction = 1;
    NcSequenceStep route[] = {
        { 4, &x, 120, 1080, NC_EASE_CUBIC_IN_OUT, turn },
        { 0.4, NULL, 0, 0, NC_EASE_LINEAR, NULL },
        { 4, &x, 1080, 120, NC_EASE_CUBIC_IN_OUT, turn },
        { 0.4, NULL, 0, 0, NC_EASE_LINEAR, NULL }
    };
    NcSequence flight = nc_make_sequence(route, 4, &direction);
    NcCamera2D follow = { {120, 225}, {200, 225}, 0, 1 };
    NcCamera2D close = { {120, 225}, {200, 225}, 0, 2 };
    NcCameraShake shake = {0};
    NcTimer blink = nc_make_timer(0.5, true);
    bool light = true;

    while (!nc_window_should_close())
    {
        float dt = nc_get_frame_time();
        if (nc_key_pressed(NC_KEY_SPACE))
            shake = nc_make_camera_shake(12, 0.45f, 37);
        if (nc_update_timer(&blink, dt) % 2)
            light = !light;
        if (nc_update_sequence(&flight, dt))
            nc_restart_sequence(&flight);
        nc_update_animation(&wings, dt);
        NcVec2 pos = { x, 225 + nc_update_tween(&lift, dt) };
        nc_camera2d_follow(&follow, pos, 0.13f, dt);
        nc_camera2d_constrain(&follow, (NcRect){0, 0, 1200, 450}, nc_vec2(400, 450));
        close.target = pos;
        close.offset = nc_vec2_add(nc_vec2(200, 225), nc_update_camera_shake(&shake, dt));

        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);
        NcSprite sprite = nc_get_animation_sprite(wings);
        nc_begin_view2d(follow, 0, 0, 400, 450);
        draw_world(sheet, sprite, pos, direction);
        nc_end_view2d();
        nc_begin_view2d(close, 400, 0, 400, 450);
        draw_world(sheet, sprite, pos, direction);
        nc_end_view2d();
        nc_draw_rectangle(398, 0, 4, 450, NC_WHITE);
        nc_draw_rounded_rectangle((NcRect){14, 14, 166, 32}, 8, NC_NOCTURNE);
        if (light)
            nc_draw_circle(30, 30, 5, NC_LIME);
        nc_draw_text(44, 21, NC_WHITE, "Follow camera");
        nc_draw_text(420, 21, NC_WHITE, "2x zoom   |   SPACE shake");
        nc_end_drawing();
        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }
    nc_unload_texture(sheet);
    nc_close_window();
    return 0;
}
