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

// Play a steady sine on NC_BUS_VOICE through the given bus filter, then
// return the steady-state post-filter peak. Four seconds of tone at 44.1 kHz
// keep the signal in the passband well below the engine's Nyquist limit.
static float measure_tone_peak(int freq, NcBusFilter filter, float cutoff, float q)
{
    const int rate = 44100;
    const int frames = rate * 4;
    int16_t *pcm = (int16_t *)malloc((size_t)frames * sizeof(int16_t));
    if (pcm == NULL)
    {
        check(false, "tone buffer allocated");
        return 0.0f;
    }
    for (int i = 0; i < frames; i++)
        pcm[i] = (int16_t)(sine_at(i, freq, rate) * 8000.0);

    NcSound tone = nc_load_sound_from_pcm(pcm, frames, 1, rate);
    free(pcm);
    if (tone.data == NULL)
    {
        check(false, "tone sound loads");
        return 0.0f;
    }

    nc_route_sound(tone, NC_BUS_VOICE);
    nc_set_bus(NC_BUS_VOICE, (NcBusSettings){.volume = 1.0f, .filter = filter,
                                             .cutoff = cutoff, .q = q});
    nc_bus_peak(NC_BUS_VOICE);
    nc_play_sound(tone);
    wait_s(0.3);               // steady state, past the filter transient
    nc_bus_peak(NC_BUS_VOICE); // discard startup samples
    wait_s(0.15);
    float peak = nc_bus_peak(NC_BUS_VOICE);
    nc_stop_sound(tone);
    nc_unload_sound(tone);
    nc_set_bus(NC_BUS_VOICE, (NcBusSettings){.volume = 1.0f});
    nc_bus_peak(NC_BUS_VOICE);
    return peak;
}

static void filter_checks(bool mixing)
{
    check(!nc_set_bus(NC_BUS_COUNT, (NcBusSettings){.volume = 1.0f,
                                                    .filter = NC_BUS_FILTER_LOWPASS,
                                                    .cutoff = 1000.0f, .q = 0.707f}) &&
              !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1.0f,
                                                     .filter = (NcBusFilter)9,
                                                     .cutoff = 1000.0f, .q = 0.707f}),
          "filter rejects invalid bus and type");
    check(!nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1.0f,
                                                   .filter = NC_BUS_FILTER_LOWPASS,
                                                   .cutoff = NAN, .q = 0.707f}) &&
              !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1.0f,
                                                       .filter = NC_BUS_FILTER_LOWPASS,
                                                       .cutoff = 19.9f, .q = 0.707f}) &&
              !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1.0f,
                                                       .filter = NC_BUS_FILTER_LOWPASS,
                                                       .cutoff = 20000.1f, .q = 0.707f}) &&
              !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1.0f,
                                                       .filter = NC_BUS_FILTER_LOWPASS,
                                                       .cutoff = INFINITY, .q = 0.707f}) &&
              !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1.0f,
                                                       .filter = NC_BUS_FILTER_LOWPASS,
                                                       .cutoff = 1000.0f, .q = NAN}) &&
              !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1.0f,
                                                       .filter = NC_BUS_FILTER_LOWPASS,
                                                       .cutoff = 1000.0f, .q = 0.09f}) &&
              !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1.0f,
                                                       .filter = NC_BUS_FILTER_LOWPASS,
                                                       .cutoff = 1000.0f, .q = 10.1f}),
          "filter rejects NaN and out-of-range cutoff and q");
    check(nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 0.0f,
                                                 .filter = NC_BUS_FILTER_LOWPASS,
                                                 .cutoff = 20.0f, .q = 0.1f}) &&
              nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 4.0f,
                                                     .filter = NC_BUS_FILTER_HIGHPASS,
                                                     .cutoff = 20000.0f, .q = 10.0f}) &&
              nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1.0f}),
          "filter accepts range bounds and disables cleanly");
    check(nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1.0f,
                                                 .filter = NC_BUS_FILTER_NONE,
                                                 .cutoff = NAN, .q = NAN}),
          "disabled filter ignores cutoff and q");

    if (!mixing)
    {
        printf("  bus filter attenuation not measured: audio graph is not mixing\n");
        return;
    }

    // Measure steady-state peaks before and after each filter. With the
    // filter off, NaN cutoff/q are ignored and both tones should pass.
    float raw_low = measure_tone_peak(100, NC_BUS_FILTER_NONE, 0.0f, 0.0f);
    float raw_high = measure_tone_peak(8000, NC_BUS_FILTER_NONE, NAN, NAN);
    printf("  unfiltered peaks: 100 Hz %.3f, 8 kHz %.3f\n", raw_low, raw_high);
    check(raw_low > 0.05f && raw_high > raw_low * 0.4f,
          "unfiltered tones reach the bus with the effect disabled");

    // 1 kHz low-pass, Butterworth Q: 100 Hz passes, 8 kHz is far below it.
    float lp_low = measure_tone_peak(100, NC_BUS_FILTER_LOWPASS, 1000.0f, 0.70710678f);
    float lp_high = measure_tone_peak(8000, NC_BUS_FILTER_LOWPASS, 1000.0f, 0.70710678f);
    printf("  1 kHz low-pass peaks: 100 Hz %.3f, 8 kHz %.3f\n", lp_low, lp_high);
    check(lp_low > 0.05f && lp_low > raw_low * 0.7f, "low-pass passes 100 Hz");
    check(lp_high < lp_low * 0.15f, "low-pass attenuates 8 kHz at least 16 dB");

    // 1 kHz high-pass, Butterworth Q: 8 kHz passes, 100 Hz is far below it.
    float hp_low = measure_tone_peak(100, NC_BUS_FILTER_HIGHPASS, 1000.0f, 0.70710678f);
    float hp_high = measure_tone_peak(8000, NC_BUS_FILTER_HIGHPASS, 1000.0f, 0.70710678f);
    printf("  1 kHz high-pass peaks: 100 Hz %.3f, 8 kHz %.3f\n", hp_low, hp_high);
    check(hp_high > 0.05f && hp_high > raw_high * 0.7f, "high-pass passes 8 kHz");
    check(hp_low < hp_high * 0.15f, "high-pass attenuates 100 Hz at least 16 dB");

    // Q controls resonance at cutoff: a 1 kHz tone through a 1 kHz low-pass
    // is boosted by roughly Q, so Q 4 must be clearly above Q 0.5.
    float q_low = measure_tone_peak(1000, NC_BUS_FILTER_LOWPASS, 1000.0f, 0.5f);
    float q_high = measure_tone_peak(1000, NC_BUS_FILTER_LOWPASS, 1000.0f, 4.0f);
    printf("  1 kHz low-pass at cutoff: Q 0.5 %.3f, Q 4 %.3f\n", q_low, q_high);
    check(q_high > q_low * 3.0f, "Q changes resonance at cutoff");
}

static void mixer_before_init(void)
{
    NcBusSettings s = {.volume = 1.0f};
    check(!nc_set_bus(NC_BUS_SFX, s) && !nc_set_bus(NC_BUS_COUNT, s),
          "bus setup before init is rejected");
    check(!nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1.0f,
                                                  .filter = NC_BUS_FILTER_LOWPASS,
                                                  .cutoff = 1000.0f, .q = 0.707f}) &&
              !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1.0f,
                                                      .filter = NC_BUS_FILTER_NONE,
                                                      .cutoff = NAN, .q = NAN}),
          "bus filter before init is rejected");
    check(nc_bus_peak(NC_BUS_SFX) == 0, "bus peak before init is zero");
    NcSound no_sound = {NULL};
    NcMusic no_music = {NULL};
    check(!nc_route_sound(no_sound, NC_BUS_SFX) && !nc_route_music(no_music, NC_BUS_MUSIC),
          "routing before init is rejected");
}

static bool mixer_checks(void)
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
    return mixing;
}

// Capture a single impulse response. Only inspect the results after closing
// the engine, which joins the mixer thread even on a silent backend.
static struct {
    unsigned generated, observed, first, second;
    float peak;
} impulse;

static void emit_impulse(float *out, unsigned frames, unsigned rate, void *user)
{
    (void)rate;
    (void)user;
    if (!impulse.generated && frames)
        out[0] = 0.25f;
    impulse.generated += frames;
}

static void observe_echo(float *out, unsigned frames, unsigned rate, void *user)
{
    (void)rate;
    (void)user;
    for (unsigned i = 0; i < frames; ++i)
    {
        ++impulse.observed;
        if (out[2 * i] > 0.05f)
        {
            if (!impulse.first)
                impulse.first = impulse.observed;
            else if (!impulse.second)
                impulse.second = impulse.observed;
            if (out[2 * i] > impulse.peak)
                impulse.peak = out[2 * i];
        }
    }
}

// At 48 kHz, a 400 Hz tone has exactly 120 frames per cycle. Measure
// positive crossings after the pitch shifter's first 50 ms window.
static unsigned tone_frames, active_frames, crossings;
static float previous;

static void emit_tone(float *out, unsigned frames, unsigned rate, void *user)
{
    (void)user;
    for (unsigned i = 0; i < frames; ++i)
        out[2 * i] = (float)sine_at(tone_frames++ % 120, 400, rate) * 0.1f;
}

static void observe_pitch(float *out, unsigned frames, unsigned rate, void *user)
{
    (void)user;
    for (unsigned i = 0; i < frames; ++i)
    {
        float value = out[2 * i];
        if (tone_frames > rate / 20 + frames)
        {
            ++active_frames;
            if (previous <= 0 && value > 0)
                ++crossings;
        }
        previous = value;
    }
}

static void extra_audio_checks(bool mixing)
{
    check(!nc_set_bus(NC_BUS_SFX, (NcBusSettings){.delay_feedback = 1}) &&
          !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.delay_seconds = NAN}) &&
          !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.pitch_semitones = 13}) &&
          !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.reverb = -1}) &&
          !nc_set_bus(NC_BUS_SFX, (NcBusSettings){.distortion = INFINITY}),
          "invalid bus effects rejected");
    check(!nc_open_audio_stream(NC_BUS_COUNT, fill_constant, NULL).data &&
          !nc_open_audio_stream(NC_BUS_SFX, NULL, NULL).data, "invalid streams rejected");
    float level = 0.125f;
    check(nc_set_bus(NC_BUS_VOICE, (NcBusSettings){.volume = 1, .pitch_semitones = 7,
                                                   .reverb = 1}), "wet reverb and pitch enabled");
    NcAudioStream stream = nc_open_audio_stream(NC_BUS_VOICE, fill_constant, &level);
    check(stream.data != NULL, "procedural stream opens");
    if (mixing)
    {
        wait_s(0.25);
        nc_bus_peak(NC_BUS_VOICE);
        wait_s(0.1);
        check(nc_bus_peak(NC_BUS_VOICE) > level * 1.5f, "reverb reflections build up on a pitched stream");
    }
    nc_close_audio_stream(stream);
    nc_close_audio_stream(stream);
    nc_set_bus(NC_BUS_VOICE, (NcBusSettings){.volume = 1});

    NcSound sound = nc_load_sound(NC_TEST_DIR "nc_test_music.wav");
    check(!nc_set_sound_voice_limit(sound, 9) && nc_set_sound_voice_limit(sound, 1) &&
          nc_play_sound_priority(sound, 4) && !nc_play_sound_priority(sound, 3) &&
          nc_play_sound_priority(sound, 4) && nc_play_sound_priority(sound, 5),
          "only equal or higher priority can steal a full pool");
    nc_stop_sound(sound);
    NcCamera3D camera = {.target = {0, 0, -1}, .up = {0, 1, 0}};
    NcAudioSource src = {.position = {0, 0, -30}, .velocity = {0, 0, 1},
                         .min_distance = 1, .max_distance = 100, .rolloff = 1, .doppler = 1};
    check(!nc_set_audio_listener((NcCamera3D){0}, (NcVec3){0}) &&
          nc_set_audio_listener(camera, (NcVec3){0}) &&
          !nc_set_sound_3d(sound, &(NcAudioSource){0}) && nc_set_sound_3d(sound, &src),
          "3D listener and source validated");
    nc_play_sound(sound);
    if (mixing)
    {
        wait_s(0.15);
        nc_bus_peak(NC_BUS_SFX);
        wait_s(0.1);
        float far_peak = nc_bus_peak(NC_BUS_SFX);
        src.position.z = -1;
        nc_set_sound_3d(sound, &src);
        wait_s(0.15);
        check(far_peak > 0 && nc_bus_peak(NC_BUS_SFX) > 5 * far_peak,
              "distance attenuates spatial audio");
    }
    nc_set_sound_3d(sound, NULL);
    nc_unload_sound(sound);

    const char *path = NC_TEST_DIR "nc_test_music.wav";
    check(!nc_load_music_loop(path, 1, 0).data && !nc_load_music_loop(path, 1, 5).data,
          "invalid and out-of-file loop points rejected");
    NcMusic a = nc_load_music_loop(path, 0.05, 0.15), b = nc_load_music(path);
    nc_play_music(a);
    wait_s(0.35);
    float pos = nc_get_music_time_played(a);
    check(nc_music_is_playing(a) && pos >= 0.049f && pos <= 0.151f,
          "intro plays once, loop wraps at custom boundary");
    check(!nc_crossfade_music(a, a, 1) && !nc_crossfade_music(a, b, NAN) &&
          nc_crossfade_music(a, b, 0.1f), "crossfade validates and starts");
    wait_s(0.25);
    check(!nc_music_is_playing(a) && nc_music_is_playing(b), "crossfade stops only outgoing track");
    nc_play_music(a);
    check(nc_music_is_playing(a), "faded track can restart");
    nc_unload_music(a);
    nc_unload_music(b);
}

int main(int argc, char **argv)
{
    printf("== audio ==\n");
    nc_set_log_level(NC_LOG_WARNING);

    write_wav(NC_TEST_DIR "nc_test_sfx.wav", 0.2, 22050);
    write_wav(NC_TEST_DIR "nc_test_music.wav", 4.0, 22050);

    mixer_before_init();
    check(!nc_init_audio_ex((NcAudioConfig){.sample_rate = 1}) &&
          !nc_init_audio_ex((NcAudioConfig){.playback = "__missing_nocturne_device__"}),
          "invalid sample rate and unknown device rejected");
    nc_init_audio();
    check(nc_is_audio_ready(), "audio engine ready (null backend if no device)");
    check(nc_audio_sample_rate() && !nc_init_audio_ex((NcAudioConfig){0}), "engine configuration locked while open");
    NcAudioDevice device;
    check(nc_audio_devices(false, &device, 1) >= 0 && nc_audio_devices(true, NULL, 0) >= 0,
          "playback and capture enumeration");
    nc_audio_devices_changed();
    check(!nc_start_recording(NULL, 48000, NULL, NULL), "recording requires callback");
    nc_stop_recording();
    // Optional native decoder fixtures can be passed on the command line.
    for (int i = 1; i < argc; ++i)
    {
        NcSound effect = nc_load_sound(argv[i]);
        NcMusic track = nc_load_music(argv[i]);
        check(effect.data && track.data && nc_get_music_time_length(track) > 0, argv[i]);
        nc_unload_music(track);
        nc_unload_sound(effect);
    }
    bool mixing = mixer_checks();
    filter_checks(mixing);
    extra_audio_checks(mixing);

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
    check(nc_init_audio_ex((NcAudioConfig){.sample_rate = 48000, .period_frames = 256}) &&
          nc_audio_sample_rate() == 48000, "engine reopens with requested format");
    check(nc_set_bus(NC_BUS_SFX, (NcBusSettings){.volume = 1, .distortion = 0.5f,
              .delay_seconds = 0.025f, .delay_feedback = 0.5f, .delay_mix = 1,
              .processor = observe_echo}), "echo configured");
    check(nc_open_audio_stream(NC_BUS_SFX, emit_impulse, NULL).data != NULL, "impulse stream opens");
    check(nc_set_bus(NC_BUS_MUSIC, (NcBusSettings){.volume = 1, .pitch_semitones = 12,
              .processor = observe_pitch}) && nc_open_audio_stream(NC_BUS_MUSIC, emit_tone, NULL).data,
          "octave pitch shifter configured");
    wait_s(0.25);
    NcSound again = nc_load_sound(NC_TEST_DIR "nc_test_sfx.wav");
    check(again.data != NULL, "sounds load again after reopen");
    nc_close_audio();

    if (active_frames > 2400)
        check(fabs(48000.0 * crossings / active_frames - 800) < 25, "400 Hz shifts up to 800 Hz");
    if (impulse.generated)
        check(impulse.second - impulse.first == 1200 && impulse.peak > 0.7f,
              "distortion drives impulse and echo repeats exactly 25 ms later");
    check(!nc_audio_sample_rate() && !nc_audio_devices_changed(), "device state clears on close");
    remove(NC_TEST_DIR "nc_test_sfx.wav");
    remove(NC_TEST_DIR "nc_test_music.wav");

    printf(failures == 0 ? "AUDIO TESTS PASSED\n" : "AUDIO TESTS FAILED (%d)\n", failures);
    return (failures == 0) ? 0 : 1;
}
