/*
    38_mixer.c - mixer buses: SFX, music and voice with volume, mute, a
    built-in low/high-pass filter and a user processor, plus per-bus peak
    meters.

    Two sound effects and a looping music track are generated at startup, so
    the example needs no asset files. Each plays through its own bus; the SFX
    bus runs a low-pass filter (F changes its type, UP/DOWN sweeps cutoff) and
    a soft-clip processor on the audio thread. E toggles echo and reverb;
    P shifts the pitch of a voice moving across the listener's field.
*/

#include "nocturne.h"
#include "temp_file.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define RATE 22050

static void make_sound(NcSound *out, int frames, double freq, double decay)
{
    int16_t *pcm = (int16_t *)malloc((size_t)frames * sizeof(int16_t));
    for (int i = 0; i < frames; i++)
    {
        double t = (double)i / RATE;
        double env = pow(1.0 - (double)i / frames, decay);
        pcm[i] = (int16_t)(sin(2.0 * 3.14159265 * freq * t) * env * 9000.0);
    }
    *out = nc_load_sound_from_pcm(pcm, frames, 1, RATE);
    free(pcm);
}

static void write_pad(const char *path)
{
    int frames = 2 * RATE;
    int16_t *pcm = (int16_t *)malloc((size_t)frames * sizeof(int16_t));
    for (int i = 0; i < frames; i++)
    {
        double t = (double)i / RATE;
        // A minor-ish drone that loops cleanly at 1 Hz / 1.5 Hz / 2 Hz.
        double wave = sin(2.0 * 3.14159265 * 110.0 * t) +
                      0.6 * sin(2.0 * 3.14159265 * 165.0 * t) +
                      0.4 * sin(2.0 * 3.14159265 * 220.0 * t);
        pcm[i] = (int16_t)(wave * 2500.0);
    }

    FILE *f = fopen(path, "wb");
    if (f == NULL)
    {
        fprintf(stderr, "cannot write %s\n", path);
        exit(1);
    }
    long data_bytes = (long)frames * 2;
    unsigned int rate = RATE;
    fwrite("RIFF", 1, 4, f);
    unsigned int chunk = 36 + (unsigned int)data_bytes;
    fwrite(&chunk, 4, 1, f);
    fwrite("WAVEfmt ", 1, 8, f);
    unsigned int fmt_size = 16;
    fwrite(&fmt_size, 4, 1, f);
    unsigned short fmt = 1, ch = 1;
    fwrite(&fmt, 2, 1, f);
    fwrite(&ch, 2, 1, f);
    fwrite(&rate, 4, 1, f);
    unsigned int byte_rate = rate * 2;
    fwrite(&byte_rate, 4, 1, f);
    unsigned short block = 2, bits = 16;
    fwrite(&block, 2, 1, f);
    fwrite(&bits, 2, 1, f);
    fwrite("data", 1, 4, f);
    fwrite(&data_bytes, 4, 1, f);
    fwrite(pcm, 2, (size_t)frames, f);
    fclose(f);
    free(pcm);
}

// Runs on the audio thread: no allocation, no blocking, no engine calls.
static void soft_clip(float *stereo, unsigned frames, unsigned rate, void *user)
{
    (void)rate;
    float gain = *(const float *)user;
    for (unsigned i = 0; i < frames * 2; i++)
        stereo[i] = tanhf(stereo[i] * gain);
}

static void meter(int x, int y, float peak, NcColor color)
{
    nc_draw_rectangle(x, y, 360, 12, NC_DARKGRAY);
    float width = 360.0f * (peak > 1.0f ? 1.0f : peak);
    if (width > 0.0f)
        nc_draw_rectangle(x, y, width, 12, color);
}

static const char *filter_name(NcBusFilter filter)
{
    switch (filter)
    {
    case NC_BUS_FILTER_LOWPASS:
        return "low-pass";
    case NC_BUS_FILTER_HIGHPASS:
        return "high-pass";
    default:
        return "off";
    }
}

int main(void)
{
    if (!nc_open_window(720, 360, "Nocturne / Mixer"))
        return 1;
    nc_set_target_fps(60);
    nc_init_audio();

    float drive = 2.5f;
    NcBusSettings sfx = {.volume = 0.8f, .processor = soft_clip, .user = &drive,
                         .filter = NC_BUS_FILTER_LOWPASS, .cutoff = 1200.0f, .q = 0.7071f};
    NcBusSettings voice = {.volume = 1.0f};
    NcBusSettings music_bus = {.volume = 0.5f};
    nc_set_bus(NC_BUS_SFX, sfx);
    nc_set_bus(NC_BUS_VOICE, voice);
    nc_set_bus(NC_BUS_MUSIC, music_bus);

    NcSound blip, voice_sound;
    make_sound(&blip, RATE / 8, 880.0, 2.0);
    make_sound(&voice_sound, RATE / 3, 196.0, 0.7);
    nc_route_sound(voice_sound, NC_BUS_VOICE);
    nc_set_sound_voice_limit(voice_sound, 2);
    NcCamera3D listener = {.target = {0, 0, -1}, .up = {0, 1, 0}};
    nc_set_audio_listener(listener, (NcVec3){0});
    NcAudioSource source = {.position = {0, 0, -2}, .min_distance = 2,
                            .max_distance = 20, .rolloff = 1, .doppler = 1};
    float phase = 0;

#ifdef _WIN32
    char track[MAX_PATH];
    if (!temp_file(track))
    {
        nc_close_window();
        return 1;
    }
#else
    const char *track = "/tmp/nocturne_mixer.wav";
#endif
    write_pad(track);
    NcMusic music = nc_load_music_loop(track, 0.5, 1.5);
    nc_route_music(music, NC_BUS_MUSIC);
    nc_play_music(music);

    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);

        phase += nc_get_frame_time();
        source.position.x = 4 * sinf(phase);
        source.velocity.x = 4 * cosf(phase);
        nc_set_sound_3d(voice_sound, &source);
        if (nc_key_pressed(NC_KEY_E))
        {
            sfx.delay_seconds = 0.18f;
            sfx.delay_feedback = 0.45f;
            sfx.delay_mix = sfx.delay_mix ? 0 : 0.4f;
            sfx.reverb = sfx.delay_mix ? 0.3f : 0;
            nc_set_bus(NC_BUS_SFX, sfx);
        }
        if (nc_key_pressed(NC_KEY_P))
        {
            voice.pitch_semitones = voice.pitch_semitones ? 0 : 7;
            nc_set_bus(NC_BUS_VOICE, voice);
        }
        if (nc_key_pressed(NC_KEY_ONE))
            nc_play_sound(blip);
        if (nc_key_pressed(NC_KEY_TWO))
            nc_play_sound(voice_sound);
        if (nc_key_pressed(NC_KEY_SPACE))
        {
            if (nc_music_is_playing(music))
                nc_pause_music(music);
            else
                nc_resume_music(music);
        }
        if (nc_key_pressed(NC_KEY_M))
        {
            sfx.mute = !sfx.mute;
            nc_set_bus(NC_BUS_SFX, sfx);
        }
        if (nc_key_pressed(NC_KEY_V))
        {
            voice.mute = !voice.mute;
            nc_set_bus(NC_BUS_VOICE, voice);
        }
        if (nc_key_pressed(NC_KEY_B))
        {
            music_bus.mute = !music_bus.mute;
            nc_set_bus(NC_BUS_MUSIC, music_bus);
        }
        if (nc_key_pressed(NC_KEY_RIGHT) && music_bus.volume < 1.0f)
        {
            music_bus.volume += 0.1f;
            nc_set_bus(NC_BUS_MUSIC, music_bus);
        }
        if (nc_key_pressed(NC_KEY_LEFT) && music_bus.volume > 0.1f)
        {
            music_bus.volume -= 0.1f;
            nc_set_bus(NC_BUS_MUSIC, music_bus);
        }
        if (nc_key_pressed(NC_KEY_F))
        {
            if (sfx.filter == NC_BUS_FILTER_LOWPASS)
                sfx.filter = NC_BUS_FILTER_HIGHPASS;
            else if (sfx.filter == NC_BUS_FILTER_HIGHPASS)
                sfx.filter = NC_BUS_FILTER_NONE;
            else
                sfx.filter = NC_BUS_FILTER_LOWPASS;
            nc_set_bus(NC_BUS_SFX, sfx);
        }
        if (sfx.filter != NC_BUS_FILTER_NONE)
        {
            // Hold UP/DOWN to sweep the cutoff exponentially while playing.
            float dt = nc_get_frame_time();
            if (dt > 0.1f)
                dt = 0.1f;
            float cutoff = sfx.cutoff;
            float step = expf(dt * 4.0f);
            if (nc_key_down(NC_KEY_UP))
                cutoff *= step;
            if (nc_key_down(NC_KEY_DOWN))
                cutoff /= step;
            if (cutoff < 20.0f)
                cutoff = 20.0f;
            if (cutoff > 20000.0f)
                cutoff = 20000.0f;
            if (cutoff != sfx.cutoff)
            {
                sfx.cutoff = cutoff;
                nc_set_bus(NC_BUS_SFX, sfx);
            }
        }

        // Each call reads and resets that bus's peak since the last frame.
        float peak_sfx = nc_bus_peak(NC_BUS_SFX);
        float peak_music = nc_bus_peak(NC_BUS_MUSIC);
        float peak_voice = nc_bus_peak(NC_BUS_VOICE);

        nc_draw_text(20, 24, NC_WHITE, "mixer buses");
        nc_draw_text(20, 52, NC_GRAY, "1 blip   2 voice   SPACE music");
        nc_draw_text(20, 72, NC_GRAY, "M mute SFX   V mute voice   B mute music   LEFT/RIGHT music volume");
        nc_draw_text(20, 90, NC_GRAY, "F SFX filter (off/low/high)   UP/DOWN cutoff");
        nc_draw_text(20, 120, NC_WHITE, "SFX    %.1f%s", sfx.volume, sfx.mute ? " (muted)" : "");
        meter(150, 118, peak_sfx, NC_ORANGE);
        nc_draw_text(20, 156, NC_WHITE, "MUSIC  %.1f%s", music_bus.volume, music_bus.mute ? " (muted)" : "");
        meter(150, 154, peak_music, NC_SKYBLUE);
        nc_draw_text(20, 192, NC_WHITE, "VOICE  %.1f%s", voice.volume, voice.mute ? " (muted)" : "");
        meter(150, 190, peak_voice, NC_LIME);
        if (sfx.filter == NC_BUS_FILTER_NONE)
            nc_draw_text(20, 228, NC_GRAY, "SFX filter: off");
        else
            nc_draw_text(20, 228, NC_GRAY, "SFX filter: %s, cutoff %.0f Hz, Q %.2f",
                         filter_name(sfx.filter), sfx.cutoff, sfx.q);
        nc_draw_text(20, 254, NC_GRAY, "E echo + reverb: %s    P voice pitch: %+.0f semitones",
                     sfx.delay_mix ? "on" : "off", voice.pitch_semitones);
        nc_draw_text(20, 280, NC_GRAY, "Voice position: %+.1f m    %u Hz", source.position.x,
                     nc_audio_sample_rate());
        nc_draw_text(20, 310, NC_DARKGRAY, "%d fps - ESC quits", nc_get_fps());

        nc_end_drawing();
        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_unload_sound(blip);
    nc_unload_sound(voice_sound);
    nc_unload_music(music);
    remove(track);
    nc_close_audio();
    nc_close_window();
    return 0;
}
