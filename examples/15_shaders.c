/*
    15_shaders.c - custom shaders: load, uniforms, modes, hot reload

    A pulsating tint shader runs over a textured scene. Edit the .glsl
    files in examples/ while this runs in a debug build and the shader
    recompiles on save (that is nc_begin_shader_mode() noticing the file
    changed on disk). SPACE shows the same scene without the shader.
*/

#include "nocturne.h"

// The 2D pipeline contract: attributes aPos/aColor/aUV, uniforms
// uMvp/uTexture. Anything else is ours.
static const char *TINT_VS =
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

static const char *TINT_FS =
    "varying vec4 vColor;                          \n"
    "varying vec2 vUV;                             \n"
    "uniform sampler2D uTexture;                   \n"
    "uniform vec2 uCenter;                         \n"
    "uniform float uTime;                          \n"
    "void main()                                   \n"
    "{                                             \n"
    "    vec4 tex = texture2D(uTexture, vUV);      \n"
    "    float d = distance(vUV, uCenter);         \n"
    "    float wave = 0.5 + 0.5 * sin(uTime * 4.0 - d * 14.0); \n"
    "    vec3 tint = mix(vec3(1.0), vec3(0.3, 0.6, 1.4), wave); \n"
    "    gl_FragColor = vec4(tex.rgb * vColor.rgb * tint, tex.a * vColor.a); \n"
    "}                                             \n";

int main(void)
{
    nc_open_window(800, 450, "Nocturne: shaders");
    nc_set_target_fps(60);

    NcShader shader = nc_load_shader_from_string(TINT_VS, TINT_FS);
    if (shader.id == 0)
        return 1;
    int loc_center = nc_get_shader_location(shader, "uCenter");
    int loc_time = nc_get_shader_location(shader, "uTime");

    // A generated texture: no asset files needed for this example.
    NcImage img = nc_gen_image_color(256, 256, NC_SKYBLUE);
    for (int y = 0; y < img.height; y++)
        for (int x = 0; x < img.width; x++)
            if (((x / 32) + (y / 32)) % 2 == 0)
                nc_image_draw_pixel(&img, x, y, NC_NOCTURNE);
    NcTexture tex = nc_load_texture_from_image(img);
    nc_unload_image(img);

    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);

        // The scene: a grid of sprites.
        if (nc_key_down(NC_KEY_SPACE))
        {
            // No shader mode: the built-in pipeline.
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 7; x++)
                    nc_draw_texture(tex, 80 + x * 96, 50 + y * 96, NC_WHITE);
        }
        else
        {
            float t = (float)nc_get_time();
            float center[2] = { 0.5f, 0.5f };
            nc_begin_shader_mode(shader);
            nc_set_shader_value(shader, loc_time, &t, 1);
            nc_set_shader_value(shader, loc_center, center, 2);
            for (int y = 0; y < 4; y++)
                for (int x = 0; x < 7; x++)
                    nc_draw_texture(tex, 80 + x * 96, 50 + y * 96, NC_WHITE);
            nc_end_shader_mode();
        }

        nc_draw_text(10, 10, NC_SOFTWHITE,
                     "custom tint shader - SPACE: builtin shader | %d draw calls, %d triangles",
                     nc_get_render_stats().draw_calls, nc_get_render_stats().triangles);
        nc_end_drawing();
    }

    nc_unload_texture(tex);
    nc_unload_shader(shader);
    nc_close_window();
    return 0;
}
