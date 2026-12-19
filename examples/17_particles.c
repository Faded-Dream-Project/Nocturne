/* A 3D fountain and a 2D cursor trail use the same particle simulation. */
#include "nocturne.h"

static NcTexture make_glow(void)
{
    NcImage image = nc_gen_image_color(32, 32, NC_TRANSPARENT);
    for (int y = 0; y < 32; y++)
        for (int x = 0; x < 32; x++)
        {
            float u = (x - 15.5f) / 16, v = (y - 15.5f) / 16;
            float a = 1 - u*u - v*v;
            if (a > 0)
                nc_image_draw_pixel(&image, x, y, nc_fade(NC_WHITE, a*a));
        }
    NcTexture glow = nc_load_texture_from_image(image);
    nc_unload_image(image);
    return glow;
}

int main(void)
{
    nc_open_window(800, 450, "Nocturne - particles");
    nc_set_target_fps(60);
    NcTexture glow = make_glow();
    NcCamera3D camera = { { 5, 3, 6 }, { 0, 1.6f, 0 }, { 0, 1, 0 }, 48, NC_CAMERA_PERSPECTIVE };
    NcParticle sparks[768], trail[128];
    NcParticleSettings fountain = {
        { 0, 7, 0 }, { 1.5f, 1, 1.5f }, { 0, -9, 0 },
        320, 1.35f, 0.26f, 0, NC_COLOR(60, 170, 255, 195)
    };
    NcParticleSettings cursor = {
        { 0, -45, 0 }, { 70, 50, 0 }, { 0, 250, 0 },
        90, 0.55f, 22, 0, NC_ORANGE
    };
    NcParticleEmitter jet = nc_make_particle_emitter(sparks, 768, fountain, 42);
    NcParticleEmitter mouse = nc_make_particle_emitter(trail, 128, cursor, 7);

    const char *status = "S save fountain.ncp   |   L reload";
    while (!nc_window_should_close())
    {
        float dt = nc_get_frame_time();
        mouse.position = nc_vec3(nc_get_mouse_x(), nc_get_mouse_y(), 0);
        if (nc_key_pressed(NC_KEY_S))
            status = nc_save_particle_settings("fountain.ncp", jet.settings)
                   ? "Saved fountain.ncp   |   Edit it and press L" : "Cannot save fountain.ncp";
        if (nc_key_pressed(NC_KEY_L))
            status = nc_load_particle_settings("fountain.ncp", &jet.settings)
                   ? "Loaded fountain.ncp" : "Missing or invalid fountain.ncp";
        nc_update_particles(&jet, dt);
        nc_update_particles(&mouse, dt);
        if (nc_key_pressed(NC_KEY_SPACE))
            nc_emit_particles(&jet, 200);

        nc_begin_drawing();
        nc_clear(NC_COLOR(9, 8, 24, 255));
        nc_begin_mode3d(camera);
        nc_draw_grid(12, 1);
        nc_set_depth_write(false);
        nc_set_blend_mode(NC_BLEND_ADD);
        nc_draw_particles_3d(&jet, glow);
        nc_end_mode3d();
        int calls = nc_get_render_stats().draw_calls;
        nc_draw_particles_2d(&mouse, glow);
        nc_set_blend_mode(NC_BLEND_ALPHA);
        nc_draw_text(16, 16, NC_WHITE, "SPACE burst   |   Move the mouse for sparks");
        nc_draw_text(16, 40, NC_SKYBLUE, "%d billboards + grid   /   %d draw calls", jet.count, calls);
        nc_draw_text(16, 410, NC_WHITE, "%s", status);
        nc_end_drawing();
        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_unload_texture(glow);
    nc_close_window();
    return 0;
}
