/*
    test_shader.c - custom shaders, render textures, render statistics

    Rendering is verified by pixel readback like the other suites. The
    offscreen tests draw into an NcRenderTexture, blit it to the window and
    check the result; the depth test renders two 3D cubes into a target
    with a depth attachment and checks that the front one wins.

    The reload test writes GLSL files and rewrites them between
    checks; the automatic hot-reload path is exercised live by
    examples/15_shaders.c instead, because it depends on filesystem mtimes
    (1 s granularity) and would slow the suite down.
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

// The 2D pipeline contract every custom shader must satisfy.
static const char *PASS_THROUGH_VS =
    "attribute vec2 aPos;                          \n"
    "attribute vec4 aColor;                        \n"
    "attribute vec2 aUV;                           \n"
    "uniform mat4 uMvp;                            \n"
    "varying vec4 vColor;                          \n"
    "varying vec2 vUV;                             \n"
    "void main()                                   \n"
    "{                                             \n"
    "    vColor = aColor;                          \n"
    "    vUV = aUV;                                \n"
    "    gl_Position = uMvp * vec4(aPos, 0.0, 1.0);\n"
    "}                                             \n";

// Fragment shader whose whole job is to paint uTint; nothing else.
static const char *TINT_FS =
    "varying vec4 vColor; varying vec2 vUV;         \n"
    "uniform vec4 uTint;                            \n"
    "void main() { gl_FragColor = uTint; }          \n";

static void write_file(const char *path, const char *content)
{
    FILE *f = fopen(path, "w");
    if (f == NULL)
        return;
    fputs(content, f);
    fclose(f);
}

int main(void)
{
    printf("== shader ==\n");
    nc_set_log_level(NC_LOG_WARNING);

    check(nc_open_window(128, 128, "nocturne shader tests"), "window opens");
    nc_set_target_fps(0);

    // ------------------------------------------------------------------
    // Shader mode + uniform upload
    // ------------------------------------------------------------------
    {
        NcShader shader = nc_load_shader_from_string(PASS_THROUGH_VS, TINT_FS);
        check(shader.id != 0, "shader compiles from string");

        int tint_loc = nc_get_shader_location(shader, "uTint");
        check(tint_loc >= 0, "uniform location found");
        check(nc_get_shader_location(shader, "uNoSuchUniform") == -1, "absent uniform gives -1");

        // Custom shader paints exactly what uTint says.
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_begin_shader_mode(shader);
        float green[4] = { 0.0f, 1.0f, 0.5f, 1.0f };
        nc_set_shader_value(shader, tint_loc, green, 4);
        nc_draw_rectangle(16, 16, 96, 96, NC_WHITE);
        nc_end_shader_mode();
        nc_end_drawing();
        {
            NcImage s = snap();
            check(pixel_is(s, 64, 64, NC_COLOR(0, 255, 128, 255), 4), "custom shader paints uTint");
            check(pixel_is(s, 4, 4, NC_BLACK, 4), "outside the rect untouched");
            nc_unload_image(s);
        }

        // Uniforms apply per batch flush: restart the mode to change them
        // mid-frame (documented behavior).
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_begin_shader_mode(shader);
        float red[4] = { 1.0f, 0.0f, 0.0f, 1.0f };
        nc_set_shader_value(shader, tint_loc, red, 4);
        nc_draw_rectangle(0, 0, 64, 128, NC_WHITE);
        nc_end_shader_mode();
        nc_begin_shader_mode(shader);
        float blue[4] = { 0.0f, 0.0f, 1.0f, 1.0f };
        nc_set_shader_value(shader, tint_loc, blue, 4);
        nc_draw_rectangle(64, 0, 64, 128, NC_WHITE);
        nc_end_shader_mode();
        nc_end_drawing();
        {
            NcImage s = snap();
            check(pixel_is(s, 32, 64, NC_RED, 4), "uTint red applies");
            check(pixel_is(s, 96, 64, NC_BLUE, 4), "uTint blue after mode restart");
            nc_unload_image(s);
        }

        // Int uniforms upload too (a sampler would use them).
        {
            NcShader si = nc_load_shader_from_string(PASS_THROUGH_VS,
                "varying vec4 vColor; varying vec2 vUV;                 \n"
                "uniform ivec2 uPair;                                   \n"
                "void main() { gl_FragColor = vec4(uPair.x, uPair.y, 0.0, 1.0); } \n");
            check(si.id != 0, "ivec shader compiles");
            int pair_loc = nc_get_shader_location(si, "uPair");
            nc_begin_drawing();
            nc_clear(NC_BLACK);
            nc_begin_shader_mode(si);
            int pair[2] = { 0, 1 };
            nc_set_shader_value_int(si, pair_loc, pair, 2);
            nc_draw_rectangle(16, 16, 96, 96, NC_WHITE);
            nc_end_shader_mode();
            nc_end_drawing();
            NcImage s = snap();
            check(pixel_is(s, 64, 64, NC_GREEN, 4), "ivec uniform uploads");
            nc_unload_image(s);
            nc_unload_shader(si);
        }

        // Matrix uniforms upload.
        {
            NcShader sm = nc_load_shader_from_string(PASS_THROUGH_VS,
                "varying vec4 vColor; varying vec2 vUV;                          \n"
                "uniform mat4 uMat;                                              \n"
                "void main() { gl_FragColor = vec4(uMat[0][0], 0.0, 0.0, 1.0); } \n");
            check(sm.id != 0, "mat shader compiles");
            int mat_loc = nc_get_shader_location(sm, "uMat");
            nc_begin_drawing();
            nc_clear(NC_BLACK);
            nc_begin_shader_mode(sm);
            NcMat4 m = nc_mat4_identity();
            m.m[0] = 1.0f; // mat[0][0]
            nc_set_shader_value_matrix(sm, mat_loc, m);
            nc_draw_rectangle(16, 16, 96, 96, NC_WHITE);
            nc_end_shader_mode();
            nc_end_drawing();
            NcImage s = snap();
            check(pixel_is(s, 64, 64, NC_RED, 4), "matrix uniform uploads");
            nc_unload_image(s);
            nc_unload_shader(sm);
        }
        nc_unload_shader(shader);
    }

    // ------------------------------------------------------------------
    // Broken sources give a null shader; null handles are harmless no-ops
    // ------------------------------------------------------------------
    {
        NcShader bad = nc_load_shader_from_string("garbage", "also garbage");
        check(bad.id == 0, "compile failure gives null shader");
        nc_begin_shader_mode(bad); // must not crash or change the pipeline
        nc_draw_rectangle(0, 0, 10, 10, NC_WHITE);
        nc_end_shader_mode();

        NcShader null_shader = { 0 };
        check(nc_get_shader_location(null_shader, "u") == -1, "location of null shader is -1");
        float v4[4] = { 0, 0, 0, 0 };
        int i1[1] = { 0 };
        nc_set_shader_value(null_shader, 0, v4, 4);                  // no-op
        nc_set_shader_value_int(null_shader, 0, i1, 1);              // no-op
        nc_set_shader_value_matrix(null_shader, 0, nc_mat4_identity()); // no-op
        check(nc_reload_shader(null_shader) == false, "reload of null shader fails");

        nc_begin_drawing();
        nc_clear(NC_LIME);
        nc_end_drawing();
        NcImage s = snap();
        check(pixel_is(s, 64, 64, NC_LIME, 4), "pipeline still works after null shader ops");
        nc_unload_image(s);
    }

    // ------------------------------------------------------------------
    // Fullscreen passes use the destination size and protect against feedback.
    {
        NcRenderTexture src = nc_load_render_texture(64, 64);
        NcRenderTexture dst = nc_load_render_texture(32, 32);
        nc_set_texture_filter(src.texture, NC_FILTER_LINEAR);
        NcShader vignette = nc_load_post_effect(NC_POST_VIGNETTE);
        NcShader crt = nc_load_post_effect(NC_POST_CRT);
        NcShader bloom = nc_load_post_effect(NC_POST_BLOOM);
        NcShader fxaa = nc_load_post_effect(NC_POST_FXAA);
        check(vignette.id && crt.id && bloom.id && fxaa.id, "post shaders compiled");
        check(!nc_load_post_effect((NcPostEffect)-1).id, "bad post effect rejected");
        nc_begin_drawing();
        nc_begin_texture_mode(src);
        nc_clear(NC_WHITE);
        check(!nc_draw_fullscreen_pass(src.texture, vignette), "feedback rejected");
        nc_end_texture_mode();
        nc_begin_texture_mode(dst);
        check(nc_draw_fullscreen_pass(src.texture, vignette), "offscreen fullscreen pass");
        nc_end_texture_mode();
        nc_clear(NC_BLACK);
        nc_draw_texture(dst.texture, 0, 0, NC_WHITE);
        NcImage s = snap();
        check(pixel_is(s, 16, 16, NC_WHITE, 3) && s.pixels[0].r < 90, "vignette falloff");
        nc_unload_image(s);
        nc_draw_fullscreen_pass(src.texture, crt);
        s = snap();
        check(pixel_is(s, 0, 0, NC_BLACK, 3) && s.pixels[64 * s.width + 64].r > 140,
              "CRT curved border");
        nc_unload_image(s);
        nc_begin_texture_mode(src);
        nc_clear(NC_BLACK);
        nc_draw_triangle((NcVec2){0, 0}, (NcVec2){64, 0}, (NcVec2){0, 64}, NC_WHITE);
        nc_end_texture_mode();
        nc_begin_texture_mode(dst);
        nc_draw_fullscreen_pass(src.texture, bloom);
        nc_end_texture_mode();
        nc_draw_fullscreen_pass(src.texture, fxaa);
        nc_draw_texture(dst.texture, 0, 0, NC_WHITE);
        s = snap();
        check(s.pixels[16 * s.width + 16].r > 0 && pixel_is(s, 30, 30, NC_BLACK, 4),
              "bloom spreads highlights locally");
        check(pixel_is(s, 40, 40, NC_WHITE, 4) && pixel_is(s, 100, 100, NC_BLACK, 4),
              "FXAA preserves flat regions");
        nc_unload_image(s);
        nc_end_drawing();
        nc_unload_shader(vignette);
        nc_unload_shader(crt);
        nc_unload_shader(bloom);
        nc_unload_shader(fxaa);
        nc_unload_render_texture(dst);
        nc_unload_render_texture(src);
    }

    // Render texture: draw offscreen, blit, verify pixels
    // ------------------------------------------------------------------
    {
        NcRenderTexture rt = nc_load_render_texture(64, 64);
        check(rt.id != 0 && rt.texture.id != 0 && rt.depth.id != 0, "render texture created");
        check(rt.texture.width == 64 && rt.texture.height == 64, "target size is as requested");

        NcRenderTexture bad_rt = nc_load_render_texture(0, 32);
        check(bad_rt.id == 0, "zero-size render texture rejected");

        // Draw into the target; coordinates run 0..64.
        nc_begin_drawing();
        nc_begin_texture_mode(rt);
        nc_clear(NC_BLACK);
        nc_draw_rectangle(16, 16, 32, 32, NC_GREEN);
        // Readback inside texture mode sees the target, not the window.
        {
            NcImage t = snap();
            check(t.width == 64 && t.height == 64, "readback inside texture mode has target size");
            check(pixel_is(t, 32, 32, NC_GREEN, 4), "target pixel is green");
            NcColor probe = nc_read_screen_pixel(32, 32);
            check(probe.g == 255 && probe.r == 0 && probe.b == 0, "single-pixel target readback");
            nc_unload_image(t);
        }
        // Scissor clips in target coordinates: the full red rect drawn
        // under a top-half scissor may only paint the top half.
        nc_begin_scissor(0, 0, 64, 32);
        nc_draw_rectangle(0, 0, 64, 64, NC_RED);
        nc_end_scissor();
        nc_end_texture_mode();
        nc_end_drawing();

        // Blit the target to the window, stretched to 128x128 (2x, so
        // NEAREST filtering maps target pixels exactly).
        nc_begin_drawing();
        nc_clear(NC_WHITE);
        NcRect src = { 0, 0, 64, 64 };
        NcRect dst = { 0, 0, 128, 128 };
        NcVec2 pivot = { 0, 0 };
        nc_draw_texture_pro(rt.texture, src, dst, pivot, 0.0f, NC_WHITE);
        nc_end_drawing();
        {
            NcImage s = snap();
            // (32,16) in the target = red (painted under the scissor).
            check(pixel_is(s, 64, 32, NC_RED, 8), "blit shows the scissored red");
            // (32,40): below the scissor -> the green rect shows through.
            check(pixel_is(s, 64, 80, NC_GREEN, 8), "red clipped, green shows through");
            // (8,40): outside the green rect, below the scissor -> black.
            check(pixel_is(s, 16, 80, NC_BLACK, 8), "clear color survives");
            nc_unload_image(s);
        }

        // Read the cleared depth attachment through a custom sampler.
        // The color attachment has green here, so aliasing color fails.
        NcShader depth = nc_load_shader_from_string(PASS_THROUGH_VS,
            "varying vec2 vUV; uniform sampler2D uTexture;\n"
            "void main() { float z = texture2D(uTexture, vUV).r; gl_FragColor = vec4(z,z,z,1.0); }");
        check(depth.id != 0, "depth sampler compiles");
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_begin_shader_mode(depth);
        nc_draw_texture(rt.depth, 0, 0, NC_WHITE);
        nc_end_shader_mode();
        nc_end_drawing();
        NcImage depth_image = snap();
        check(pixel_is(depth_image, 32, 40, NC_WHITE, 4), "depth texture samples cleared depth");
        nc_unload_image(depth_image);
        nc_unload_shader(depth);

        // Nested texture mode is refused; the outer target stays active.
        NcRenderTexture rt2 = nc_load_render_texture(32, 32);
        nc_begin_texture_mode(rt);
        nc_begin_texture_mode(rt2); // refused with a warning
        nc_clear(NC_YELLOW);        // goes to rt (outer)
        nc_end_texture_mode();

        // A texture mode left open across a frame is closed automatically.
        nc_begin_texture_mode(rt2);
        nc_clear(NC_BLACK);
        nc_begin_drawing(); // warn + implicit close, then a normal frame
        nc_end_drawing();

        nc_unload_render_texture(rt2);
        nc_unload_render_texture(rt2); // double unload is safe
        nc_unload_render_texture(rt);
    }

    // ------------------------------------------------------------------
    // Resolve before readback, continue drawing, then sample the final texture.
    {
        check(!nc_load_render_texture_msaa(16, 16, 0).id, "reject zero samples");
        NcRenderTexture ms = nc_load_render_texture_msaa(32, 32, 4);
        check(ms.id && ms.samples >= 1, "MSAA target or single-sample fallback");
        printf("  render target samples: %d\n", ms.samples);
        nc_begin_drawing();
        nc_begin_texture_mode(ms);
        nc_clear(NC_BLACK);
        nc_draw_triangle((NcVec2){0, 0}, (NcVec2){32, 0}, (NcVec2){0, 32}, NC_WHITE);
        NcImage first = snap();
        // (4,27) lies exactly on x+y=32 at pixel centers. Vulkan resolves
        // it to half intensity at 4x MSAA. Check full coverage inside.
        check(pixel_is(first, 4, 16, NC_WHITE, 4) && pixel_is(first, 28, 16, NC_BLACK, 4),
              "readback resolves active target");
        if (ms.samples > 1)
        {
            bool partial = false;
            for (int i = 0; i < first.width * first.height; i++)
                if (first.pixels[i].r > 0 && first.pixels[i].r < 255)
                    partial = true;
            check(partial, "MSAA edge has partial coverage");
        }
        nc_unload_image(first);
        nc_begin_scissor(20, 20, 12, 12);
        nc_draw_rectangle(0, 0, 32, 32, NC_BLUE);
        nc_end_texture_mode();
        nc_end_scissor();
        nc_clear(NC_BLACK);
        nc_draw_texture(ms.texture, 0, 0, NC_WHITE);
        nc_end_drawing();
        NcImage final = snap();
        check(pixel_is(final, 4, 4, NC_WHITE, 4), "scissor does not clip resolve");
        check(pixel_is(final, 24, 24, NC_BLUE, 4), "drawing resumes after readback");
        nc_unload_image(final);
        nc_unload_render_texture(ms);
    }

    // Depth attachment: 3D into a render target, near cube wins
    // ------------------------------------------------------------------
    {
        NcRenderTexture rt = nc_load_render_texture_msaa(128, 128, 4);
        check(rt.id != 0, "3D render texture created");

        NcCamera3D camera = { 0 };
        camera.position = nc_vec3(0.0f, 2.0f, 5.0f);
        camera.target = nc_vec3(0.0f, 0.0f, 0.0f);
        camera.up = nc_vec3(0.0f, 1.0f, 0.0f);
        camera.fov_y = 60.0f;
        camera.projection = NC_CAMERA_PERSPECTIVE;

        nc_begin_drawing();
        nc_begin_texture_mode(rt);
        nc_clear(NC_WHITE);
        nc_begin_mode3d(camera);
        // A red cube at the origin and a blue one behind it; the depth
        // buffer must keep the near (red) one visible.
        nc_draw_cube(nc_vec3(0.0f, 0.0f, 0.0f), nc_vec3(1, 1, 1), NC_RED);
        nc_draw_cube(nc_vec3(0.0f, 0.0f, -2.0f), nc_vec3(1, 1, 1), NC_BLUE);
        nc_end_mode3d();
        nc_end_texture_mode();
        nc_end_drawing();

        nc_begin_drawing();
        nc_clear(NC_WHITE);
        NcRect src = { 0, 0, 128, 128 };
        NcRect dst = { 0, 0, 128, 128 };
        NcVec2 pivot = { 0, 0 };
        nc_draw_texture_pro(rt.texture, src, dst, pivot, 0.0f, NC_WHITE);
        nc_end_drawing();
        {
            NcImage s = snap();
            NcColor c = s.pixels[64 * s.width + 64];
            check(c.r > c.b, "depth buffer keeps the near cube visible");
            nc_unload_image(s);
        }
        nc_unload_render_texture(rt);
    }

    // ------------------------------------------------------------------
    // Reload from files (the machinery behind hot reload)
    // ------------------------------------------------------------------
    {
        const char *vs_path = NC_TEST_DIR "nc_test_reload.vs.glsl";
        const char *fs_path = NC_TEST_DIR "nc_test_reload.fs.glsl";
        write_file(vs_path, PASS_THROUGH_VS);
        write_file(fs_path,
            "varying vec4 vColor; varying vec2 vUV;              \n"
            "void main() { gl_FragColor = vec4(1, 0, 0, 1); }     \n");

        NcShader shader = nc_load_shader(vs_path, fs_path);
        check(shader.id != 0, "shader loads from files");

        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_begin_shader_mode(shader);
        nc_draw_rectangle(24, 24, 80, 80, NC_WHITE);
        nc_end_shader_mode();
        nc_end_drawing();
        {
            NcImage s = snap();
            check(pixel_is(s, 64, 64, NC_RED, 4), "file shader paints red");
            nc_unload_image(s);
        }

        // Same source files, new color: reload swaps the program under the
        // same handle.
        write_file(fs_path,
            "varying vec4 vColor; varying vec2 vUV;              \n"
            "void main() { gl_FragColor = vec4(0, 0, 1, 1); }     \n");
        check(nc_reload_shader(shader), "reload compiles the new sources");

        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_begin_shader_mode(shader);
        nc_draw_rectangle(24, 24, 80, 80, NC_WHITE);
        nc_end_shader_mode();
        nc_end_drawing();
        {
            NcImage s = snap();
            check(pixel_is(s, 64, 64, NC_BLUE, 4), "reloaded shader paints blue");
            nc_unload_image(s);
        }

        // A broken edit is refused and keeps the old program running.
        write_file(fs_path, "this is not a shader");
        check(nc_reload_shader(shader) == false, "broken reload fails");
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_begin_shader_mode(shader);
        nc_draw_rectangle(24, 24, 80, 80, NC_WHITE);
        nc_end_shader_mode();
        nc_end_drawing();
        {
            NcImage s = snap();
            check(pixel_is(s, 64, 64, NC_BLUE, 4), "old program survives a broken reload");
            nc_unload_image(s);
        }

        // Reload from strings is refused (nothing to re-read).
        NcShader str_shader = nc_load_shader_from_string(PASS_THROUGH_VS,
            "void main() { gl_FragColor = vec4(1,1,1,1); }");
        check(nc_reload_shader(str_shader) == false, "reload of string shader fails");
        nc_unload_shader(str_shader);
        nc_unload_shader(shader);
    }

    // ------------------------------------------------------------------
    // Render statistics
    // ------------------------------------------------------------------
    {
        // One frame of plain 2D: three same-texture shapes batch into at
        // least one flush (draw call); triangles scale with the shapes.
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_draw_rectangle(0, 0, 10, 10, NC_WHITE);
        nc_draw_circle(64, 64, 20, NC_WHITE);
        nc_draw_triangle(nc_vec2(10, 100), nc_vec2(50, 100), nc_vec2(30, 60), NC_WHITE);
        nc_end_drawing();

        NcRenderStats stats = nc_get_render_stats();
        check(stats.draw_calls >= 1, "draw calls counted");
        check(stats.triangles >= 6, "triangles counted");
        check(stats.vertices >= 12, "vertices counted");

        // A 3D frame counts the mesh draws too.
        NcCamera3D camera = { 0 };
        camera.position = nc_vec3(0.0f, 2.0f, 5.0f);
        camera.target = nc_vec3(0.0f, 0.0f, 0.0f);
        camera.up = nc_vec3(0.0f, 1.0f, 0.0f);
        camera.fov_y = 60.0f;
        camera.projection = NC_CAMERA_PERSPECTIVE;
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_begin_mode3d(camera);
        nc_draw_cube(nc_vec3(0.0f, 0.0f, 0.0f), nc_vec3(1, 1, 1), NC_RED);
        nc_end_mode3d();
        nc_end_drawing();
        stats = nc_get_render_stats();
        check(stats.draw_calls >= 1 && stats.triangles >= 12, "3D mesh draws counted");

        // Stats reset at every nc_begin_drawing.
        nc_begin_drawing();
        stats = nc_get_render_stats();
        check(stats.draw_calls == 0 && stats.triangles == 0, "stats reset per frame");
        nc_end_drawing();
    }

    // ------------------------------------------------------------------
    // Shutdown with a live shader + target still registered
    // ------------------------------------------------------------------
    {
        NcShader shader = nc_load_shader_from_string(PASS_THROUGH_VS,
            "void main() { gl_FragColor = vec4(1, 1, 0, 1); }");
        NcRenderTexture rt = nc_load_render_texture(16, 16);
        nc_close_window(); // must clean up without touching dead GL objects

        // After the window is gone everything is a safe no-op.
        nc_begin_shader_mode(shader);
        nc_end_shader_mode();
        nc_unload_shader(shader);
        nc_begin_texture_mode(rt);
        nc_end_texture_mode();
        nc_unload_render_texture(rt);
        NcRenderStats stats = nc_get_render_stats();
        check(stats.draw_calls == 0, "stats after close are zero");
        check(true, "shader/texture ops after close are no-ops");
    }

    if (failures == 0)
        printf("SHADER TESTS PASSED\n");
    else
        printf("SHADER TESTS FAILED (%d)\n", failures);
    return failures == 0 ? 0 : 1;
}
