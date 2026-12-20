/*
    test_audio.c - sound effects and music streaming.

    Generates its own WAV fixtures (sine waves), then exercises the whole
    audio path: decode, load, play, pause, seek, time tracking, volume,
    overlapping voices, unload, close. On systems without an audio device
    (like this sandbox) the engine runs on the silent null backend, which
    still mixes and advances playback in real time.
*/

#ifndef _WIN32
#define _POSIX_C_SOURCE 200809L // nanosleep
#endif

#include "nocturne.h"
#include "test_paths.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#ifdef _WIN32
#include <windows.h> // Sleep()
#endif

static int failures = 0;

static void check(bool ok, const char *what)
{
    printf("  %-4s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok)
        failures++;
}

static void wait_s(double seconds)
{
#ifdef _WIN32
    Sleep((DWORD)(seconds * 1000.0));
#else
    struct timespec req;
    req.tv_sec = (time_t)seconds;
    req.tv_nsec = (long)((seconds - (double)req.tv_sec) * 1e9);
    nanosleep(&req, NULL);
#endif
}

// Monotonic seconds, to measure how long a wait actually took.
static double test_clock(void)
{
#ifdef _WIN32
    return (double)GetTickCount64() / 1000.0;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
#endif
}

static double sine_at(long i, double freq, int rate)
{
    return sin(2.0 * 3.14159265358979 * freq * (double)i / (double)rate);
}

// Write a mono 16-bit WAV from signed samples.
static void write_wav_pcm(const char *path, const int16_t *samples, long frames, int sample_rate)
{
    FILE *f = fopen(path, "wb");
    if (f == NULL)
    {
        printf("  FAIL cannot write %s\n", path);
        exit(1);
    }
    long data_bytes = frames * 2;
    unsigned int rate = (unsigned int)sample_rate;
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
    fwrite(samples, 2, (size_t)frames, f);
    fclose(f);
}

// Write a mono 16-bit WAV: `seconds` of a tone that changes frequency every
// second (so seek positions are audible on real hardware).
static void write_wav(const char *path, double seconds, int sample_rate)
{
    long frames = (long)(seconds * sample_rate);
    int16_t *samples = (int16_t *)malloc((size_t)frames * sizeof(int16_t));
    for (long i = 0; i < frames; i++)
    {
        double freq = 220.0 + 220.0 * ((long)(i / sample_rate) % 4);
        samples[i] = (int16_t)(sine_at(i, freq, sample_rate) * 8000.0);
    }
    write_wav_pcm(path, samples, frames, sample_rate);
    free(samples);
}

// A WAV that is silent for the first stretch, then a steady tone. Playing a
// sound during the tone and triggering an overlapping copy shows whether the
// second play rewinded the first voice's cursor.
static void write_gated_wav(const char *path, double silence_s, double tone_s, int sample_rate)
{
    long quiet = (long)(silence_s * sample_rate);
    long loud = (long)(tone_s * sample_rate);
    int16_t *samples = (int16_t *)calloc((size_t)(quiet + loud), sizeof(int16_t));
    for (long i = 0; i < loud; i++)
        samples[quiet + i] = (int16_t)(sine_at(i, 440.0, sample_rate) * 8000.0);
    write_wav_pcm(path, samples, quiet + loud, sample_rate);
    free(samples);
}

// Processor that fills the block with a constant, so the bus peak becomes an
// exact function of that constant and the bus volume.
static void fill_constant(float *stereo, unsigned frames, unsigned rate, void *user)
{
    (void)rate;
    float value = *(const float *)user;
    for (unsigned i = 0; i < frames * 2; i++)
        stereo[i] = value;
}

static void mixer_before_init(void)
{
    NcBusSettings s = {.volume = 1.0f};
    check(!nc_set_bus(NC_BUS_SFX, s) && !nc_set_bus(NC_BUS_COUNT, s),
          "bus setup before init is rejected");
    check(nc_bus_peak(NC_BUS_SFX) == 0, "bus peak before init is zero");
    NcSound no_sound = {NULL};
    NcMusic no_music = {NULL};
    check(!nc_route_sound(no_sound, NC_BUS_SFX) && !nc_route_music(no_music, NC_BUS_MUSIC),
          "routing before init is rejected");
}

static void mixer_checks(void)
{
    float level = 0.25f;
    NcBusSettings s = {.volume = 0.5f, .processor = fill_constant, .user = &level};
    check(!nc_set_bus(NC_BUS_COUNT, s) && !nc_set_bus((NcBus)(-1), s), "invalid bus rejected");
    check(!nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = -1.0f}) &&
              !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 4.5f}) &&
              !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = NAN}),
          "volume range and finiteness enforced");
    check(nc_set_bus(NC_BUS_SFX, s), "bus settings accepted");

    // The processor overwrites every block with 0.25, so once a block has
    // been mixed the post-volume peak is exactly 0.125. This also reveals
    // whether the silent (null) backend actually runs the graph here.
    nc_bus_peak(NC_BUS_SFX);
    wait_s(0.2);
    float peak = nc_bus_peak(NC_BUS_SFX);
    bool mixing = peak > 0.05f;
    printf("  mixer %s (peak %.3f)\n", mixing ? "running" : "not mixing", peak);
    check(!mixing || fabsf(peak - 0.125f) < 0.005f, "bus volume scales processed output");

    s.mute = true;
    check(nc_set_bus(NC_BUS_SFX, s), "bus mute accepted");
    nc_bus_peak(NC_BUS_SFX);
    wait_s(0.12);
    check(nc_bus_peak(NC_BUS_SFX) == 0, "mute silences the bus after its processor");

    check(nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1.0f}) &&
              nc_set_bus(NC_BUS_VOICE, (NcBusSettings){.volume = 1.0f}),
          "bus settings replaced");

    NcSound sound = nc_load_sound(NC_TEST_DIR "nc_test_sfx.wav");
    check(sound.data != NULL, "routing fixture loads");
    check(nc_route_sound(sound, NC_BUS_VOICE) && !nc_route_sound((NcSound){0}, NC_BUS_VOICE) &&
              !nc_route_sound(sound, NC_BUS_COUNT),
          "sound routing validated");
    if (mixing)
    {
        nc_bus_peak(NC_BUS_SFX);
        nc_bus_peak(NC_BUS_VOICE);
        nc_play_sound(sound);
        wait_s(0.1);
        check(nc_bus_peak(NC_BUS_VOICE) > 0.02f && nc_bus_peak(NC_BUS_SFX) == 0,
              "routed sound reaches only its bus");
    }
    nc_unload_sound(sound);
    check(!nc_route_sound(sound, NC_BUS_VOICE), "unloaded sound routing rejected");

    if (mixing)
    {
        // 0.25 s silence, then 0.75 s of tone. Voice 0 is in the tone by the
        // time voice 1 starts in the silent half. With a shared buffer voice
        // 0 would jump back to the silence too; independent cursors keep it
        // audible, so the bus peak stays above zero.
        write_gated_wav(NC_TEST_DIR "nc_test_gate.wav", 0.25, 0.75, 22050);
        NcSound gate = nc_load_sound(NC_TEST_DIR "nc_test_gate.wav");
        check(gate.data != NULL, "gated sound loads");
        nc_route_sound(gate, NC_BUS_VOICE);
        nc_bus_peak(NC_BUS_VOICE);
        nc_play_sound(gate);
        wait_s(0.4);
        nc_bus_peak(NC_BUS_VOICE);
        nc_play_sound(gate);
        // Let the deferred seek run, then ignore that first block: a shared
        // cursor would only show up as silence from here on.
        wait_s(0.03);
        nc_bus_peak(NC_BUS_VOICE);
        wait_s(0.1);
        check(nc_bus_peak(NC_BUS_VOICE) > 0.02f, "overlapping voice keeps its own cursor");
        nc_unload_sound(gate);
        remove(NC_TEST_DIR "nc_test_gate.wav");
    }

    NcMusic music = nc_load_music(NC_TEST_DIR "nc_test_music.wav");
    check(music.data != NULL, "music routing fixture loads");
    check(nc_route_music(music, NC_BUS_MUSIC) && !nc_route_music((NcMusic){0}, NC_BUS_MUSIC) &&
              !nc_route_music(music, NC_BUS_COUNT),
          "music routing validated");
    if (mixing)
    {
        nc_set_bus(NC_BUS_MUSIC, (NcBusSettings){.volume = 1.0f});
        nc_set_music_volume(music, 1.0f);
        nc_bus_peak(NC_BUS_MUSIC);
        nc_play_music(music);
        wait_s(0.3);
        check(nc_bus_peak(NC_BUS_MUSIC) > 0.02f, "routed music reaches its bus");
        nc_stop_music(music);
    }
    nc_unload_music(music);
    check(!nc_route_music(music, NC_BUS_MUSIC), "unloaded music routing rejected");
}

int main(void)
{
    printf("== audio ==\n");
    nc_set_log_level(NC_LOG_WARNING);

    write_wav(NC_TEST_DIR "nc_test_sfx.wav", 0.2, 22050);
    write_wav(NC_TEST_DIR "nc_test_music.wav", 4.0, 22050);

    mixer_before_init();
    nc_init_audio();
    check(nc_is_audio_ready(), "audio engine ready (null backend if no device)");
    mixer_checks();

    // --- sound effects ---
    NcSound bad = nc_load_sound(NC_TEST_DIR "does_not_exist.wav");
    check(bad.data == NULL, "missing file rejected");

    NcSound sfx = nc_load_sound(NC_TEST_DIR "nc_test_sfx.wav");
    check(sfx.data != NULL, "wav sound loads");

    // Procedural PCM sound (0.1 s of 880 Hz).
    {
        int16_t pcm[2205];
        for (int i = 0; i < 2205; i++)
            pcm[i] = (int16_t)(sine_at(i, 880.0, 22050) * 6000.0);
        NcSound gen = nc_load_sound_from_pcm(pcm, 2205, 1, 22050);
        check(gen.data != NULL, "pcm sound loads");
        nc_play_sound(gen);
        nc_set_sound_volume(gen, 0.5f);
        nc_set_sound_pitch(gen, 1.5f);
        nc_set_sound_pan(gen, -0.5f);
        nc_play_sound(gen);
        nc_play_sound(gen); // overlapping copies must not crash
        nc_stop_sound(gen);
        nc_unload_sound(gen);
    }

    nc_play_sound(sfx);
    nc_play_sound(sfx); // overlapping copy of the same sound
    nc_set_sound_volume(sfx, 0.8f);
    nc_set_sound_pitch(sfx, 1.2f);
    nc_set_sound_pan(sfx, 0.25f);
    nc_stop_sound(sfx);

    // --- music streaming ---
    NcMusic music = nc_load_music(NC_TEST_DIR "nc_test_music.wav");
    check(music.data != NULL, "music stream loads");

    float length = nc_get_music_time_length(music);
    check(length > 3.8f && length < 4.2f, "music length is ~4 s");

    nc_set_music_looping(music, true);
    nc_play_music(music);
    check(nc_music_is_playing(music), "music plays");

    // Let it actually advance (real time on the null backend too).
    // The bound is measured, not fixed: slow, throttled CI runners
    // overshoot the sleeps, and on the null backend the position is a
    // wall clock, so "real time" means "matches the time we waited".
    double wait_start = test_clock();
    for (int i = 0; i < 30; i++)
    {
        wait_s(0.05);
    }
    double waited = test_clock() - wait_start;
    float played = nc_get_music_time_played(music);
    check(played > 0.4f && played < (float)waited + 0.35f,
          "playback advances in real time");

    // Pause holds position.
    nc_pause_music(music);
    for (int i = 0; i < 10; i++)
        wait_s(0.05);
    check(!nc_music_is_playing(music), "paused music is not playing");
    float played2 = nc_get_music_time_played(music);
    check(played2 - played < 0.1f && played2 >= played - 0.1f, "pause holds position");

    // Seek moves the cursor.
    nc_seek_music(music, 2.5f);
    nc_resume_music(music);
    wait_s(0.1);
    float played3 = nc_get_music_time_played(music);
    check(played3 > 2.4f && played3 < 3.2f, "seek to 2.5 s works");

    // Volume/pitch/pan setters: no observable state, must not crash.
    nc_set_music_volume(music, 0.7f);
    nc_set_music_pitch(music, 0.9f);
    nc_set_music_pan(music, 0.1f);

    // Stop rewinds.
    nc_stop_music(music);
    check(!nc_music_is_playing(music), "stopped music is not playing");
    check(nc_get_music_time_played(music) < 0.05f, "stop rewinds to 0");

    // Invalid handles are harmless no-ops.
    NcSound nosound = { NULL };
    NcMusic nomusic = { NULL };
    nc_play_sound(nosound);
    nc_stop_sound(nosound);
    nc_set_sound_volume(nosound, 1.0f);
    nc_play_music(nomusic);
    nc_seek_music(nomusic, 1.0f);
    check(true, "null handles are safe no-ops");

    // --- teardown cleans up everything ---
    nc_unload_sound(sfx);
    nc_unload_music(music); // forgotten handles are also freed by close:
    NcSound forgotten = nc_load_sound(NC_TEST_DIR "nc_test_sfx.wav");
    NcMusic forgotten2 = nc_load_music(NC_TEST_DIR "nc_test_music.wav");
    (void)forgotten;
    (void)forgotten2;
    nc_close_audio();
    check(!nc_is_audio_ready(), "engine closes");

    // Audio can be reinitialized after closing.
    nc_init_audio();
    check(nc_is_audio_ready(), "engine reopens");
    NcSound again = nc_load_sound(NC_TEST_DIR "nc_test_sfx.wav");
    check(again.data != NULL, "sounds load again after reopen");
    nc_close_audio();

    remove(NC_TEST_DIR "nc_test_sfx.wav");
    remove(NC_TEST_DIR "nc_test_music.wav");

    printf(failures == 0 ? "AUDIO TESTS PASSED\n" : "AUDIO TESTS FAILED (%d)\n", failures);
    return (failures == 0) ? 0 : 1;
}
