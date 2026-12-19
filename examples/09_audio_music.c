/*
    09_audio_music.c - music streaming: play, pause, seek, seek bar.

    A ~24 second arpeggio loop is generated to a temp WAV at startup, then
    streamed through the music API. Because streaming happens on the audio
    thread, playback keeps running even if the game loop stalls.
*/

#include "nocturne.h"
#include "temp_file.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#define RATE 22050

// Four bars of a simple arpeggio pattern, repeated until `seconds`.
static void make_track(const char *path, double seconds)
{
    // One octave of a pleasant arpeggio (A minor-ish), each note 1/4 second.
    static const double notes[] = { 220.0, 261.63, 329.63, 440.0,
                                     329.63, 261.63, 220.0, 293.66 };
    int note_frames = RATE / 4;
    long frames = (long)(seconds * RATE);
    int16_t *pcm = (int16_t *)malloc((size_t)frames * sizeof(int16_t));

    for (long i = 0; i < frames; i++)
    {
        int note = (int)((i / note_frames) % 8);
        double freq = notes[note];
        double t = (double)(i % note_frames) / RATE;
        double env = pow(1.0 - t * 4.0, 1.5); // quick pluck decay
        if (env < 0.0)
            env = 0.0;
        // Fundamental + soft octave for body.
        double wave = sin(2.0 * 3.14159265 * freq * t) * 0.7
                    + sin(4.0 * 3.14159265 * freq * t) * 0.3;
        pcm[i] = (int16_t)(wave * env * 7000.0);
    }

    FILE *f = fopen(path, "wb");
    if (f == NULL)
    {
        fprintf(stderr, "cannot write %s\n", path);
        exit(1);
    }
    long data_bytes = frames * 2;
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

int main(void)
{
    nc_open_window(640, 360, "Nocturne: music");
    nc_set_target_fps(60);

#ifdef _WIN32
    char track[MAX_PATH];
    if (!temp_file(track))
    {
        nc_close_window();
        return 1;
    }
#else
    const char *track = "/tmp/nocturne_track.wav";
#endif
    make_track(track, 24.0);

    NcMusic music = nc_load_music(track);
    if (music.data == NULL)
    {
        remove(track);
        printf("could not create the music track\n");
        nc_close_window();
        return 1;
    }
    nc_set_music_looping(music, true);
    nc_play_music(music);

    while (!nc_window_should_close())
    {
        float played = nc_get_music_time_played(music);
        float length = nc_get_music_time_length(music);

        // Controls.
        if (nc_key_pressed(NC_KEY_SPACE))
        {
            if (nc_music_is_playing(music))
                nc_pause_music(music);
            else
                nc_resume_music(music);
        }
        if (nc_key_pressed(NC_KEY_RIGHT))
            nc_seek_music(music, played + 2.0f);
        if (nc_key_pressed(NC_KEY_LEFT))
            nc_seek_music(music, played - 2.0f);
        nc_set_music_volume(music, nc_clamp(0.7f + nc_get_mouse_wheel() * 0.1f, 0.0f, 1.0f));

        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);

        // Seek bar.
        NcRect bar = { 40, 120, 560, 14 };
        nc_draw_rectangle(bar.x, bar.y, bar.width, bar.height, NC_DARKGRAY);
        if (length > 0.0f)
        {
            NcRect fill = { bar.x, bar.y, bar.width * (played / length), bar.height };
            if (fill.width < 0.0f)
                fill.width = 0.0f;
            nc_draw_rectangle(fill.x, fill.y, fill.width, fill.height, NC_SKYBLUE);
        }
        float knob_x = 40 + 560 * (length > 0 ? played / length : 0);
        nc_draw_circle(knob_x, 127, 9.0f, nc_music_is_playing(music) ? NC_LIME : NC_ORANGE);

        // Minute marks on the bar.
        for (int m = 1; m < (int)(length / 60.0f) + 2; m++)
            nc_draw_line(40 + 560.0f * (m * 60.0f / length), 112, 40 + 560.0f * (m * 60.0f / length),
                         142, 1.0f, nc_fade(NC_WHITE, 0.3f));

        nc_draw_text(20, 30, NC_WHITE, "music streaming");
        nc_draw_text(20, 60, NC_GRAY, "SPACE = play/pause, LEFT/RIGHT = seek, wheel = volume");
        nc_draw_text(20, 80, NC_GRAY, "%s  %d:%02d / %d:%02d",
                     nc_music_is_playing(music) ? "playing" : "paused",
                     (int)played / 60, (int)played % 60,
                     (int)length / 60, (int)length % 60);

        nc_draw_text(10, 5, NC_WHITE, "%d fps - ESC quits", nc_get_fps());
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_unload_music(music);
    nc_close_audio();
    remove(track);
    nc_close_window();
    return 0;
}
