/*
    test_2d.c - verify the 2D renderer with pixel readback.

    Each case draws something with known geometry, grabs the framebuffer
    with nc_load_image_from_screen(), and checks pixel colors at chosen
    positions. Runs headless under Xvfb (software GL is deterministic).
*/

#include "nocturne.h"
#include "test_paths.h"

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

// Compare a framebuffer pixel against a color with tolerance (blending and
// rasterization make exact equality too strict).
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

static NcImage snap(void)
{
    return nc_load_image_from_screen();
}

int main(void)
{
    printf("== 2d ==\n");
    nc_set_log_level(NC_LOG_WARNING);

    NcTexture invalid = {0};
    check(!nc_generate_texture_mipmaps(NULL) && !nc_generate_texture_mipmaps(&invalid),
          "mipmap generation rejects invalid inputs");
    nc_set_texture_wrap(invalid, NC_WRAP_REPEAT);
    check(nc_set_texture_anisotropy(invalid, 8) == 0, "anisotropy before init");
    nc_set_blend_custom(NC_FACTOR_ONE, NC_FACTOR_ONE, NC_EQUATION_ADD);

    check(nc_open_window(256, 256, "nocturne 2d tests"), "window opens");
    nc_set_target_fps(0); // uncapped: tests do not need pacing

    nc_begin_drawing();
    nc_clear(NC_BLACK);
    if (nc_clear_stencil())
    {
        nc_set_stencil_mode(NC_STENCIL_WRITE, 7);
        nc_draw_circle(64, 64, 30, NC_WHITE);
        nc_set_stencil_mode(NC_STENCIL_EQUAL, 7);
        nc_draw_rectangle(0, 0, 128, 128, NC_RED);
        nc_set_stencil_mode(NC_STENCIL_NOT_EQUAL, 7);
        nc_draw_rectangle(0, 0, 128, 128, NC_BLUE);
        nc_set_stencil_mode(NC_STENCIL_OFF, 0);
        NcImage s = snap();
        check(pixel_is(s, 64, 64, NC_RED, 4), "stencil inside mask");
        check(pixel_is(s, 8, 8, NC_BLUE, 4), "stencil outside mask");
        nc_unload_image(s);
    }
    nc_end_drawing();

    // --- clear color lands in the framebuffer ---
    nc_begin_drawing();
    nc_clear(NC_RED);
    nc_end_drawing();
    {
        NcImage s = snap();
        check(s.width == 256 && s.height == 256, "readback has window size");
        check(pixel_is(s, 128, 128, NC_RED, 4), "clear paints red center");
        check(pixel_is(s, 2, 2, NC_RED, 4), "clear paints red corner");
        nc_unload_image(s);
    }

    // --- rectangle fill ---
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    nc_draw_rectangle(32, 32, 64, 64, NC_WHITE);
    nc_end_drawing();
    {
        NcImage s = snap();
        check(pixel_is(s, 64, 64, NC_WHITE, 4), "rectangle center is white");
        check(pixel_is(s, 90, 90, NC_WHITE, 4), "rectangle near corner is white");
        check(pixel_is(s, 20, 20, NC_BLACK, 4), "outside rectangle is black");
        nc_unload_image(s);
    }

    // --- thick line: drawn along its length ---
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    nc_draw_line(32, 128, 224, 128, 8.0f, NC_GREEN);
    nc_end_drawing();
    {
        NcImage s = snap();
        check(pixel_is(s, 128, 128, NC_GREEN, 4), "line midpoint is green");
        check(pixel_is(s, 128, 126, NC_GREEN, 4), "line upper edge is green");
        check(pixel_is(s, 128, 121, NC_BLACK, 6), "above the line is black");
        check(pixel_is(s, 128, 16, NC_BLACK, 4), "far above is black");
        nc_unload_image(s);
    }

    // --- circle: filled inside, empty outside ---
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    nc_draw_circle(128, 128, 50.0f, NC_SKYBLUE);
    nc_end_drawing();
    {
        NcImage s = snap();
        check(pixel_is(s, 128, 128, NC_SKYBLUE, 4), "circle center filled");
        check(pixel_is(s, 138, 138, NC_SKYBLUE, 4), "circle off-center filled");
        check(pixel_is(s, 128, 70, NC_BLACK, 4), "above circle is background");
        check(pixel_is(s, 10, 10, NC_BLACK, 4), "corner is background");
        nc_unload_image(s);
    }

    // --- triangle ---
    nc_begin_drawing();
    nc_clear(NC_BLACK);
    nc_draw_triangle((NcVec2){ 128, 20 }, (NcVec2){ 20, 200 }, (NcVec2){ 236, 200 }, NC_MAGENTA);
    nc_end_drawing();
    {
        NcImage s = snap();
        check(pixel_is(s, 128, 150, NC_MAGENTA, 4), "triangle interior filled");
        check(pixel_is(s, 5, 196, NC_BLACK, 10), "outside triangle left corner");
        nc_unload_image(s);
    }

    // --- texture upload and draw: 2x2 checker ---
    {
        NcImage img = nc_gen_image_color(8, 8, NC_BLACK);
        for (int y = 0; y < 8; y++)
            for (int x = 0; x < 8; x++)
                if ((x / 4 + y / 4) % 2 == 0)
                    nc_image_draw_pixel(&img, x, y, NC_ORANGE);
        NcTexture tex = nc_load_texture_from_image(img);
        nc_unload_image(img);

        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_draw_texture(tex, 0, 0, NC_WHITE);
        nc_end_drawing();
        {
            NcImage s = snap();
            check(pixel_is(s, 1, 1, NC_ORANGE, 4), "checker block 0,0 orange");
            check(pixel_is(s, 6, 1, NC_BLACK, 4), "checker block 1,0 black");
            check(pixel_is(s, 1, 6, NC_BLACK, 4), "checker block 0,1 black");
            check(pixel_is(s, 6, 6, NC_ORANGE, 4), "checker block 1,1 orange");
            nc_unload_image(s);
        }
        nc_unload_texture(tex);
    }

    // A red/blue stripe repeated across three tiles. Changing sampling in
    // mid-batch must preserve the previous row's settings.
    {
        NcImage img = nc_gen_image_color(8, 4, NC_RED);
        for (int y = 0; y < 4; y++)
            for (int x = 4; x < 8; x++)
                nc_image_draw_pixel(&img, x, y, NC_BLUE);
        NcTexture tex = nc_load_texture_from_image(img);
        nc_unload_image(img);
        check(nc_generate_texture_mipmaps(&tex) && tex.mipmaps == 4, "8x4 has four mip levels");
        check(nc_generate_texture_mipmaps(&tex) && tex.mipmaps == 4, "mipmaps regenerate");
        int level = nc_set_texture_anisotropy(tex, 8);
        check(level >= 1 && level <= 8, "anisotropy respects device limit");
        check(nc_set_texture_anisotropy(tex, 0) == 1, "anisotropy off");
        nc_set_texture_filter(tex, NC_FILTER_POINT);
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        NcRect src = { 0, 0, 24, 4 };
        nc_draw_texture_rec(tex, src, 0, 0, NC_WHITE);
        nc_set_texture_wrap(tex, NC_WRAP_REPEAT);
        nc_draw_texture_rec(tex, src, 0, 4, NC_WHITE);
        nc_set_texture_wrap(tex, NC_WRAP_MIRROR);
        nc_set_texture_wrap(tex, (NcTextureWrap)-1);
        nc_draw_texture_rec(tex, src, 0, 8, NC_WHITE);
        nc_set_texture_filter(tex, NC_FILTER_TRILINEAR);
        nc_draw_texture_pro(tex, (NcRect){0}, (NcRect){0, 12, 1, 1}, (NcVec2){0}, 0, NC_WHITE);
        nc_end_drawing();
        NcImage s = snap();
        check(pixel_is(s, 9, 1, NC_BLUE, 4), "clamp extends edge");
        check(pixel_is(s, 9, 5, NC_RED, 4), "repeat starts new tile");
        check(pixel_is(s, 9, 9, NC_BLUE, 4) && pixel_is(s, 14, 9, NC_RED, 4),
              "mirror reverses second tile");
        // Mip selection at extreme minification is driver-sensitive (the
        // chosen level and its blend differ per driver); the property
        // under test is that the trilinear path still blends red and blue
        // mips rather than failing to sample at all.
        // The 1x1 destination minifies the whole texture into one sample;
        // the driver picks how deep the mip chain goes (X11 lands on a
        // blue-dominated average, the Windows llvmpipe another), but every
        // correct trilinear pick differs from the level-0 texel under the
        // sample point (pure red, r=255): a min-filtered mip was used.
        bool minified = s.pixels && s.width > 12 && ((NcColor *)s.pixels)[12].r < 200;
        check(minified, "trilinear draws averaged mip");
        nc_unload_image(s);
        nc_unload_texture(tex);
        check(!nc_generate_texture_mipmaps(&tex), "deleted texture rejected");
    }

    {
        const unsigned char red[8] = { 0, 0xf8, 0, 0, 0, 0, 0, 0 };
        check(!nc_load_compressed_texture(red, 7, 4, 4, NC_PIXELFORMAT_BC1_RGB).id,
              "reject truncated BC1");
        NcTexture tex = nc_load_compressed_texture(red, 8, 4, 4, NC_PIXELFORMAT_BC1_RGB);
        check((tex.id != 0) == nc_is_texture_format_supported(NC_PIXELFORMAT_BC1_RGB),
              "BC1 upload matches driver support");
        if (tex.id)
        {
            nc_begin_drawing();
            nc_clear(NC_BLACK);
            nc_draw_texture(tex, 0, 0, NC_WHITE);
            NcImage s = snap();
            check(pixel_is(s, 1, 1, NC_RED, 4), "BC1 sample decoded");
            nc_unload_image(s);
            nc_end_drawing();
            nc_unload_texture(tex);
        }
    }

    // --- texture rotation: 90 degrees moves left-half red to top-half ---
    {
        NcImage img = nc_gen_image_color(8, 8, NC_RED);
        for (int x = 4; x < 8; x++)
            for (int y = 0; y < 8; y++)
                nc_image_draw_pixel(&img, x, y, NC_BLUE);
        NcTexture tex = nc_load_texture_from_image(img);
        nc_unload_image(img);

        nc_begin_drawing();
        nc_clear(NC_BLACK);
        // dest 8x8 at (10,10), pivot at dest center, rotate 90 degrees:
        // red left half should now be on top.
        NcRect src = { 0, 0, 0, 0 };
        NcRect dest = { 10, 10, 8, 8 };
        NcVec2 pivot = { 4, 4 };
        nc_draw_texture_pro(tex, src, dest, pivot, 90.0f, NC_WHITE);
        nc_end_drawing();
        {
            NcImage s = snap();
            check(pixel_is(s, 14, 11, NC_RED, 8), "rotated: top half red");
            check(pixel_is(s, 14, 16, NC_BLUE, 8), "rotated: bottom half blue");
            nc_unload_image(s);
        }
        nc_unload_texture(tex);
    }

    // --- camera2d: zoom 2 doubles on-screen size; target maps to offset ---
    {
        NcCamera2D cam;
        cam.target = (NcVec2){ 100.0f, 100.0f };
        cam.offset = (NcVec2){ 128.0f, 128.0f };
        cam.rotation = 0.0f;
        cam.zoom = 2.0f;

        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_begin_mode2d(cam);
        // A 20x20 world rect at zoom 2 is 40x40 on screen; world (100,100)
        // maps to screen (128,128), so the rect spans screen (148,148)..(188,188).
        nc_draw_rectangle(110, 110, 20, 20, NC_LIME);
        nc_end_mode2d();
        nc_end_drawing();
        {
            NcImage s = snap();
            check(pixel_is(s, 150, 150, NC_LIME, 8), "camera zoom 2: rect present");
            check(pixel_is(s, 140, 140, NC_BLACK, 8), "camera zoom 2: left of rect empty");
            check(pixel_is(s, 190, 190, NC_BLACK, 8), "camera zoom 2: right of rect empty");
            nc_unload_image(s);
        }

        // screen_to_world2d must invert the camera transform.
        NcVec2 w = nc_screen_to_world2d(cam, (NcVec2){ 128.0f, 128.0f });
        check(w.x > 99.0f && w.x < 101.0f && w.y > 99.0f && w.y < 101.0f,
              "screen_to_world2d maps offset back to target");
        // zoom 2: 20 px right of center on screen = 10 px right in world.
        NcVec2 w2 = nc_screen_to_world2d(cam, (NcVec2){ 148.0f, 128.0f });
        check(w2.x > 109.0f && w2.x < 111.0f && w2.y > 99.0f && w2.y < 101.0f,
              "screen_to_world2d zoom scaling");
    }

    // --- camera2d rotation by 180 degrees flips x and y ---
    {
        NcCamera2D cam;
        cam.target = (NcVec2){ 128.0f, 128.0f };
        cam.offset = (NcVec2){ 128.0f, 128.0f };
        cam.rotation = 180.0f;
        cam.zoom = 1.0f;

        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_begin_mode2d(cam);
        // World point (180,128) is to the right of the target; with a 180
        // degree camera it lands LEFT of the screen center.
        nc_draw_circle(180, 128, 10.0f, NC_ORANGE);
        nc_end_mode2d();
        nc_end_drawing();
        {
            NcImage s = snap();
            check(pixel_is(s, 76, 128, NC_ORANGE, 10), "camera 180: dot appears mirrored");
            check(pixel_is(s, 180, 128, NC_BLACK, 10), "camera 180: original spot empty");
            nc_unload_image(s);
        }
    }

    // --- text: the default font leaves ink in the expected area ---
    {
        NcFont def = nc_load_font_default();
        check(def.base_size == 16 && def.glyph_count == 95, "default font baked");

        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_draw_text(10, 10, NC_WHITE, "Nocturne!");
        nc_end_drawing();
        {
            NcImage s = snap();
            // Scan the line area for any bright pixel.
            bool ink = false;
            for (int y = 10; y < 30 && !ink; y++)
                for (int x = 10; x < 130 && !ink; x++)
                    if (s.pixels[y * s.width + x].r > 200)
                        ink = true;
            check(ink, "text leaves white ink on the line");
            nc_unload_image(s);
        }

        check(nc_measure_text("Nocturne!", 16.0f) > 50, "measure_text gives width");
        check(nc_measure_text("N", 32.0f) > nc_measure_text("N", 16.0f),
              "measure_text scales with size");

        // A bigger font loads if a system TTF is present (DejaVu on Debian).
        NcFont big = nc_load_font("/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf", 24);
        if (big.base_size == 24)
        {
            nc_begin_drawing();
            nc_clear(NC_BLACK);
            nc_draw_text_ex(big, 10, 10, 24.0f, 0.0f, NC_WHITE, "Big");
            nc_end_drawing();
            NcImage s = snap();
            bool ink = false;
            for (int y = 10; y < 40 && !ink; y++)
                for (int x = 10; x < 80 && !ink; x++)
                    if (s.pixels[y * s.width + x].r > 200)
                        ink = true;
            check(ink, "custom font renders");
            nc_unload_image(s);
            nc_unload_font(big);
        }
        else
        {
            printf("  skip custom font (no DejaVu on this system)\n");
        }
    }

    {
        nc_begin_drawing();
        nc_clear(NC_COLOR(100, 100, 100, 255));
        nc_set_blend_mode(NC_BLEND_PREMULTIPLIED);
        nc_draw_rectangle(0, 0, 20, 20, NC_COLOR(60, 0, 0, 128));
        nc_set_blend_mode(NC_BLEND_SUBTRACT);
        nc_draw_rectangle(20, 0, 20, 20, NC_COLOR(80, 0, 0, 128));
        nc_set_blend_custom(NC_FACTOR_ONE, NC_FACTOR_ONE, NC_EQUATION_ADD);
        nc_set_blend_custom((NcBlendFactor)-1, NC_FACTOR_ONE, NC_EQUATION_SUBTRACT);
        nc_draw_rectangle(40, 0, 20, 20, NC_COLOR(0, 40, 0, 0));
        nc_end_drawing();
        NcImage s = snap();
        check(pixel_is(s, 10, 10, NC_COLOR(110, 50, 50, 255), 3), "premultiplied alpha");
        check(pixel_is(s, 30, 10, NC_COLOR(60, 100, 100, 255), 3), "subtractive blend");
        check(pixel_is(s, 50, 10, NC_COLOR(100, 140, 100, 255), 3), "custom blend factors");
        nc_unload_image(s);
    }

    // --- blend mode ADD: red + blue = magenta-ish on black ---
    {
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_set_blend_mode(NC_BLEND_ADD);
        nc_draw_rectangle(60, 60, 60, 60, NC_RED);
        nc_draw_rectangle(90, 60, 60, 60, NC_BLUE); // overlaps the red one
        nc_set_blend_mode(NC_BLEND_ALPHA);
        nc_end_drawing();
        {
            NcImage s = snap();
            NcColor got = s.pixels[75 * s.width + 75]; // red-only area
            check(got.r > 200 && got.b < 60, "add blend: red-only area red");
            got = s.pixels[75 * s.width + 115]; // overlap area
            check(got.r > 200 && got.b > 200, "add blend: overlap is red+blue");
            nc_unload_image(s);
        }
    }

    // --- scissor: drawing is clipped to the rectangle ---
    {
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_begin_scissor(0, 0, 128, 256);
        nc_draw_rectangle(0, 0, 256, 256, NC_WHITE);
        nc_end_scissor();
        nc_end_drawing();
        {
            NcImage s = snap();
            check(pixel_is(s, 10, 128, NC_WHITE, 4), "scissor: left half painted");
            check(pixel_is(s, 246, 128, NC_BLACK, 4), "scissor: right half clipped");
            nc_unload_image(s);
        }
    }

    // --- sprite draws with its pivot ---
    {
        NcImage img = nc_gen_image_color(8, 8, NC_LIME);
        NcTexture tex = nc_load_texture_from_image(img);
        nc_unload_image(img);
        NcSprite spr = nc_make_sprite(tex, (NcRect){ 0, 0, 0, 0 }, (NcVec2){ 4.0f, 4.0f });

        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_draw_sprite(spr, 100, 100, 0.0f, 2.0f, NC_WHITE);
        nc_end_drawing();
        {
            NcImage s = snap();
            check(pixel_is(s, 100, 100, NC_LIME, 4), "sprite pivot at (100,100)");
            check(pixel_is(s, 107, 107, NC_LIME, 4), "sprite scaled 2x fills 16px");
            check(pixel_is(s, 112, 112, NC_BLACK, 10), "sprite ends at 16px");
            nc_unload_image(s);
        }
        nc_unload_texture(tex);
    }

    // --- screenshots write a loadable PNG ---
    {
        nc_begin_drawing();
        nc_clear(NC_DARKPURPLE);
        nc_end_drawing();
        nc_take_screenshot(NC_TEST_DIR "nocturne_test_shot.png");
        NcImage shot = nc_load_image(NC_TEST_DIR "nocturne_test_shot.png");
        check(shot.width == 256 && shot.height == 256, "screenshot reloads with right size");
        check(pixel_is(shot, 128, 128, NC_DARKPURPLE, 4), "screenshot has the drawn color");
        nc_unload_image(shot);
        remove(NC_TEST_DIR "nocturne_test_shot.png");
    }

    // --- math sanity used by the renderer ---
    {
        NcMat4 m = nc_mat4_identity();
        NcVec3 v = nc_vec3_transform(m, (NcVec3){ 1.0f, 2.0f, 3.0f });
        check(v.x == 1.0f && v.y == 2.0f && v.z == 3.0f, "identity transform");

        NcMat4 t = nc_mat4_translate(5.0f, -2.0f, 0.0f);
        v = nc_vec3_transform(t, (NcVec3){ 1.0f, 1.0f, 0.0f });
        check(v.x == 6.0f && v.y == -1.0f, "translate transform");

        NcMat4 r = nc_mat4_rotate_z(90.0f);
        v = nc_vec3_transform(r, (NcVec3){ 1.0f, 0.0f, 0.0f });
        check(v.x > -0.001f && v.x < 0.001f && v.y > 0.999f, "rotate_z 90 maps +x to +y");
    }

    nc_close_window();
    printf(failures == 0 ? "2D TESTS PASSED\n" : "2D TESTS FAILED (%d)\n", failures);
    return (failures == 0) ? 0 : 1;
}
