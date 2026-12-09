/*
    08_audio_sound.c - sound effects: trigger, overlap, tune.

    All three sounds are generated procedurally (PCM written straight into
    the library), so the example needs no asset files. Keys 1/2/3 fire them,
    and holding them shows how overlapping copies play together.
*/

#include "nocturne.h"

#include <math.h>
#include <stdlib.h>

#define RATE 22050

static void make_zap(NcSound *out)
{
    // Laser: falling pitch with fast decay.
    int frames = 8000;
    int16_t *pcm = (int16_t *)malloc((size_t)frames * sizeof(int16_t));
    double phase = 0.0;
    for (int i = 0; i < frames; i++)
    {
        double t = (double)i / frames;
        double freq = 1200.0 * pow(0.02, t); // 1200 Hz -> 24 Hz
        phase += 2.0 * 3.14159265 * freq / RATE;
        double env = pow(1.0 - t, 2.0);
        pcm[i] = (int16_t)(sin(phase) * env * 9000.0);
    }
    *out = nc_load_sound_from_pcm(pcm, frames, 1, RATE);
    free(pcm);
}

static void make_coin(NcSound *out)
{
    // Coin: two quick square-ish tones.
    int frames = 11000;
    int16_t *pcm = (int16_t *)malloc((size_t)frames * sizeof(int16_t));
    for (int i = 0; i < frames; i++)
    {
        double freq = (i < 5500) ? 988.0 : 1319.0; // B5 then E6
        double t = fmod((double)i / RATE, 1.0 / freq);
        double square = (t < 0.5 / freq) ? 1.0 : -1.0;
        double env = pow(1.0 - (double)i / frames, 3.0);
        pcm[i] = (int16_t)(square * env * 5000.0);
    }
    *out = nc_load_sound_from_pcm(pcm, frames, 1, RATE);
    free(pcm);
}

static void make_boom(NcSound *out)
{
    // Explosion: filtered noise decaying away.
    int frames = 16000;
    int16_t *pcm = (int16_t *)malloc((size_t)frames * sizeof(int16_t));
    double state = 0.0;
    for (int i = 0; i < frames; i++)
    {
        double noise = ((double)rand() / RAND_MAX) * 2.0 - 1.0;
        state = 0.92 * state + 0.08 * noise; // cheap low-pass rumble
        double env = pow(1.0 - (double)i / frames, 1.5);
        pcm[i] = (int16_t)(state * env * 9000.0);
    }
    *out = nc_load_sound_from_pcm(pcm, frames, 1, RATE);
    free(pcm);
}

int main(void)
{
    nc_open_window(640, 360, "Nocturne: sounds");
    nc_set_target_fps(60);

    NcSound zap, coin, boom;
    make_zap(&zap);
    make_coin(&coin);
    make_boom(&boom);
    nc_set_sound_volume(boom, 0.8f);

    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);

        if (nc_key_pressed(NC_KEY_ONE))
            nc_play_sound(zap);
        if (nc_key_pressed(NC_KEY_TWO))
            nc_play_sound(coin);
        if (nc_key_pressed(NC_KEY_THREE))
            nc_play_sound(boom);

        // Hold to hear overlapping copies of the same sound.
        if (nc_key_down(NC_KEY_ONE))
            nc_play_sound(zap);

        nc_draw_text(20, 30, NC_WHITE, "sounds");
        nc_draw_text(20, 60, NC_GRAY, "1 = laser   2 = coin   3 = boom");
        nc_draw_text(20, 80, NC_GRAY, "hold 1 for overlapping laser copies");
        nc_draw_text(20, 100, NC_GRAY, "+/- = volume");
        nc_draw_text(20, 120, NC_DARKGRAY, "(generated with nc_load_sound_from_pcm)");;;

        if (nc_key_pressed(NC_KEY_EQUAL) || nc_key_pressed(NC_KEY_KP_ADD))
        {
            nc_set_sound_volume(zap, 1.0f);
            nc_set_sound_volume(coin, 1.0f);
            nc_set_sound_volume(boom, 0.8f);
        }
        if (nc_key_pressed(NC_KEY_MINUS) || nc_key_pressed(NC_KEY_KP_SUBTRACT))
        {
            nc_set_sound_volume(zap, 0.3f);
            nc_set_sound_volume(coin, 0.3f);
            nc_set_sound_volume(boom, 0.24f);
        }

        nc_draw_text(10, 5, NC_WHITE, "%d fps - ESC quits", nc_get_fps());
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_unload_sound(zap);
    nc_unload_sound(coin);
    nc_unload_sound(boom);
    nc_close_window();
    return 0;
}
