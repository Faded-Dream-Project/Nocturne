/*
    nc_audio.c - sound effects and music streaming

    The audio engine is miniaudio's `ma_engine`: it owns the device, mixes
    voices and streams music on its own thread, so nothing here needs
    pumping from the main loop. Nocturne adds:

      - a small voice pool per sound, so one NcSound can play overlapping
        copies (rapid fire, crowds) without extra API
      - a registry of loaded sounds/music so nc_close_audio can clean up
        everything safely
      - a fallback to the silent "null" backend on machines without an audio
        device, so the rest of the library still works headless
*/

#include "nc_internal.h"

#include <miniaudio.h>

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef __EMSCRIPTEN__
#include <emscripten.h> // emscripten_get_now for the null-backend music clock
// The device probe below is not compiled for the web: WebAudio stays
// suspended until the first user gesture and would fail it.
#else
#ifdef _WIN32
#include <windows.h> // Sleep for the device probe below
#else
#include <time.h> // nanosleep for the device probe below
#endif
#endif

#define NC_SOUND_MAX_VOICES 8 // simultaneous overlapping copies per sound

//----------------------------------------------------------------------------------
// Engine lifecycle
//----------------------------------------------------------------------------------

static ma_engine nc_audio_engine;
static bool nc_audio_ready = false;
static ma_context nc_audio_context; // used only by the null-backend fallback
static bool nc_audio_context_ready = false;

// Sounds/music are heap-allocated and registered here so nc_close_audio can
// release everything, even what the user forgot.
typedef struct NcSoundData {
    int16_t *frames;               // decoded PCM, owned
    uint64_t frame_count;
    int channels;
    int sample_rate;
    // One buffer per voice, all referencing the same `frames`. A shared
    // buffer would share its playback cursor, so starting or seeking one
    // overlapping copy would rewind every other copy too.
    ma_audio_buffer buffer[NC_SOUND_MAX_VOICES];
    ma_sound voices[NC_SOUND_MAX_VOICES];
    int initialized;               // voices/buffers successfully created
    int voice_cursor;
    float volume;
    float pitch;
    float pan;
    struct NcSoundData *next;
} NcSoundData;

typedef struct NcMusicData {
    ma_sound sound;
    bool loaded;
    // The null backend is silent, and on some systems (GitHub's macOS
    // runners) its mixing thread misbehaves - frames are never
    // delivered, or the pacing runs unbounded - so music position and
    // the playing state there are tracked by the engine from a wall
    // clock instead, anchored by the play/pause/seek calls below.
    bool null_playing;     // engine-tracked playing state (null backend)
    double clock_at_start; // monotonic seconds when playback last (re)started
    double pos_at_start;   // music position at that moment
    struct NcMusicData *next;
} NcMusicData;

static NcSoundData *nc__sounds = NULL;
static NcMusicData *nc__musics = NULL;

// True when the audio engine ended up on the silent null backend.
static bool nc_audio_null = false;

// Monotonic seconds for the null backend's wall-clock position.
static double nc__audio_clock(void)
{
#ifdef __EMSCRIPTEN__
    return emscripten_get_now() / 1000.0;
#elif defined(_WIN32)
    return (double)GetTickCount64() / 1000.0;
#else
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1e9;
#endif
}

// Effective wall-clock position of a music track (null backend).
static double nc__music_clock_pos(const NcMusicData *data)
{
    double pos = data->pos_at_start;
    if (data->null_playing)
        pos += nc__audio_clock() - data->clock_at_start;
    return pos;
}

#ifndef __EMSCRIPTEN__
// Coarse millisecond sleep for the device probe below (the frame
// limiter's nc__wait_frame in nc_core.c is static and finer grained
// than this needs).
static void nc__audio_sleep_ms(int ms)
{
#ifdef _WIN32
    Sleep((DWORD)ms);
#else
    struct timespec req;
    req.tv_sec = ms / 1000;
    req.tv_nsec = (long)(ms % 1000) * 1000000L;
    nanosleep(&req, NULL);
#endif
}

// Some virtualized machines (GitHub's macOS CI runners, VDI hosts)
// expose an audio HAL that opens a device which then never runs:
// ma_engine_init() succeeds, but the device thread never invokes the
// data callback, so every sound and music cursor would sit at position 0
// forever. The engine's onProcess callback runs once per device block
// even while the graph is idle, so counting it is a direct liveness
// probe. (The engine's global clock is not usable here: it only advances
// once a sound or node produces frames, which misclassifies a healthy
// idle device.) Cost: one ~100 ms pause at audio init.
// (Not compiled for the web; see the include block above.)
#if defined(_WIN32)
static volatile LONG nc__audio_probe_count = 0;

static void nc__audio_process_probe(void *user, float *frames, ma_uint64 count)
{
    (void)user;
    (void)frames;
    (void)count;
    InterlockedIncrement(&nc__audio_probe_count);
}

static LONG nc__audio_probe_read(void)
{
    return InterlockedCompareExchange(&nc__audio_probe_count, 0, 0);
}
#else
static volatile unsigned nc__audio_probe_count = 0;

static void nc__audio_process_probe(void *user, float *frames, ma_uint64 count)
{
    (void)user;
    (void)frames;
    (void)count;
    __atomic_fetch_add(&nc__audio_probe_count, 1u, __ATOMIC_RELAXED);
}

static unsigned nc__audio_probe_read(void)
{
    return __atomic_load_n(&nc__audio_probe_count, __ATOMIC_RELAXED);
}
#endif

static bool nc__audio_device_is_running(void)
{
    unsigned before = nc__audio_probe_read();
    nc__audio_sleep_ms(100);
    unsigned after = nc__audio_probe_read();
    return after != before;
}
#endif // !__EMSCRIPTEN__

static bool nc__has_sound(NcSound sound)
{
    for (NcSoundData *s = nc__sounds; s; s = s->next)
        if (s == sound.data)
            return true;
    return false;
}

static bool nc__has_music(NcMusic music)
{
    for (NcMusicData *m = nc__musics; m; m = m->next)
        if (m == music.data)
            return true;
    return false;
}

#include "nc_mixer.inc"

void nc_init_audio(void)
{
    if (nc_audio_ready)
        return;

    ma_engine_config engine_config = ma_engine_config_init();
#ifndef __EMSCRIPTEN__
    engine_config.onProcess = nc__audio_process_probe;
#endif
    ma_result result = ma_engine_init(&engine_config, &nc_audio_engine);
    if (result == MA_SUCCESS)
    {
#ifdef __EMSCRIPTEN__
        // Web: the device starts suspended until the first user gesture;
        // trust it.
        if (nc__open_buses())
        {
            nc_audio_ready = true;
            nc_log(NC_LOG_INFO, "audio device ready");
            return;
        }
        ma_engine_uninit(&nc_audio_engine);
#else
        if (nc__audio_device_is_running())
        {
            if (nc__open_buses())
            {
                nc_audio_ready = true;
                nc_log(NC_LOG_INFO, "audio device ready");
                return;
            }
            ma_engine_uninit(&nc_audio_engine);
        }
        else
        {
            // Zombie device: tear it down and continue with the null
            // backend, so playback state and cursors still work.
            nc_log(NC_LOG_WARNING,
                   "audio device opened but is not running; retrying silently");
            ma_engine_uninit(&nc_audio_engine);
        }
#endif
    }

    // No usable audio device (common in CI/containers): retry with the null
    // backend. The engine, mixing and streaming still run; output is silent.
    static const ma_backend backends[] = { ma_backend_null };
    if (ma_context_init(backends, 1, NULL, &nc_audio_context) == MA_SUCCESS)
    {
        nc_audio_context_ready = true;
        ma_engine_config config = ma_engine_config_init();
        config.pContext = &nc_audio_context;
        result = ma_engine_init(&config, &nc_audio_engine);
        if (result == MA_SUCCESS)
        {
            if (nc__open_buses())
            {
                nc_audio_ready = true;
                nc_audio_null = true;
                nc_log(NC_LOG_WARNING,
                       "no audio device found; running silently (null backend)");
                return;
            }
            ma_engine_uninit(&nc_audio_engine);
        }
        ma_context_uninit(&nc_audio_context);
        nc_audio_context_ready = false;
    }
    if (result == MA_SUCCESS)
        result = MA_ERROR; // engine opened but buses or the null context failed
    nc_log(NC_LOG_ERROR, "audio initialization failed (code %d)", (int)result);
}

static void nc__unload_sound_data(NcSoundData *sound)
{
    for (int i = 0; i < sound->initialized; i++)
    {
        ma_sound_uninit(&sound->voices[i]);
        ma_audio_buffer_uninit(&sound->buffer[i]);
    }
    free(sound->frames);
    free(sound);
}

void nc_close_audio(void)
{
    if (!nc_audio_ready)
        return;

    // Unregister and free everything still loaded.
    NcSoundData *sound = nc__sounds;
    while (sound != NULL)
    {
        NcSoundData *next = sound->next;
        nc__unload_sound_data(sound);
        sound = next;
    }
    nc__sounds = NULL;

    NcMusicData *music = nc__musics;
    while (music != NULL)
    {
        NcMusicData *next = music->next;
        ma_sound_uninit(&music->sound);
        free(music);
        music = next;
    }
    nc__musics = NULL;

    // Buses are nodes in the engine graph: uninit them before the engine.
    nc__close_buses();
    ma_engine_uninit(&nc_audio_engine);
    if (nc_audio_context_ready)
    {
        ma_context_uninit(&nc_audio_context);
        nc_audio_context_ready = false;
    }
    nc_audio_ready = false;
    nc_log(NC_LOG_INFO, "audio device closed");
}

bool nc_is_audio_ready(void)
{
    return nc_audio_ready;
}

static void nc__ensure_audio(void)
{
    if (!nc_audio_ready)
        nc_init_audio();
}

//----------------------------------------------------------------------------------
// Sound effects
//----------------------------------------------------------------------------------

// Decode any supported file to signed 16-bit PCM frames.
static bool nc__decode_file(const char *path, int16_t **out_frames,
                            uint64_t *out_frame_count, int *out_channels, int *out_sample_rate)
{
    ma_decoder_config config = ma_decoder_config_init(ma_format_s16, 0, 0); // native channels/rate
    ma_decoder decoder;
    if (ma_decoder_init_file(path, &config, &decoder) != MA_SUCCESS)
    {
        nc_log(NC_LOG_ERROR, "nc_load_sound: cannot decode %s", path);
        return false;
    }

    ma_uint64 frame_count = 0;
    ma_decoder_get_length_in_pcm_frames(&decoder, &frame_count);
    if (decoder.outputChannels == 0 || frame_count == 0 ||
        frame_count > SIZE_MAX / sizeof(int16_t) / decoder.outputChannels)
    {
        nc_log(NC_LOG_ERROR, "nc_load_sound: %s is empty", path);
        ma_decoder_uninit(&decoder);
        return false;
    }

    int16_t *frames = (int16_t *)malloc((size_t)frame_count * decoder.outputChannels * sizeof(int16_t));
    if (frames == NULL)
    {
        nc_log(NC_LOG_ERROR, "nc_load_sound: out of memory");
        ma_decoder_uninit(&decoder);
        return false;
    }

    ma_uint64 frames_read = 0;
    ma_decoder_read_pcm_frames(&decoder, frames, frame_count, &frames_read);
    // Capture these before uninit: the struct is stack memory we still own,
    // but this keeps the read clearly on a live decoder.
    int channels = (int)decoder.outputChannels;
    int sample_rate = (int)decoder.outputSampleRate;
    ma_decoder_uninit(&decoder);

    if (frames_read == 0)
    {
        nc_log(NC_LOG_ERROR, "nc_load_sound: %s decoded to nothing", path);
        free(frames);
        return false;
    }

    *out_frames = frames;
    *out_frame_count = frames_read;
    *out_channels = channels;
    *out_sample_rate = sample_rate;
    return true;
}

static NcSound nc__register_sound(int16_t *frames, uint64_t frame_count,
                                  int channels, int sample_rate)
{
    NcSound sound = { NULL };

    NcSoundData *data = (NcSoundData *)calloc(1, sizeof(NcSoundData));
    if (data == NULL)
    {
        free(frames);
        return sound;
    }

    data->frames = frames;
    data->frame_count = frame_count;
    data->channels = channels;
    data->sample_rate = sample_rate;
    data->volume = 1.0f;
    data->pitch = 1.0f;

    // Every buffer references the decoded frames (no second copy), but each
    // voice owns its buffer so each has its own playback cursor.
    ma_audio_buffer_config config =
        ma_audio_buffer_config_init(ma_format_s16, (ma_uint32)channels,
                                     frame_count, frames, NULL);
    config.sampleRate = (ma_uint32)sample_rate;
    for (int i = 0; i < NC_SOUND_MAX_VOICES; i++)
    {
        if (ma_audio_buffer_init(&config, &data->buffer[i]) != MA_SUCCESS)
        {
            nc_log(NC_LOG_ERROR, "nc_load_sound: buffer %d creation failed", i);
            nc__unload_sound_data(data);
            return sound;
        }
        if (ma_sound_init_from_data_source(&nc_audio_engine, &data->buffer[i], 0,
                                           NULL, &data->voices[i]) != MA_SUCCESS)
        {
            nc_log(NC_LOG_ERROR, "nc_load_sound: voice %d creation failed", i);
            ma_audio_buffer_uninit(&data->buffer[i]);
            nc__unload_sound_data(data);
            return sound;
        }
        // Sound effects pan across the stereo field; spatialization stays off.
        ma_sound_set_spatialization_enabled(&data->voices[i], MA_FALSE);
        ma_sound_set_volume(&data->voices[i], 1.0f);
        data->initialized++;
    }

    data->next = nc__sounds;
    nc__sounds = data;
    sound.data = data;
    nc_route_sound(sound, NC_BUS_SFX);
    return sound;
}

NcSound nc_load_sound(const char *path)
{
    NcSound sound = { NULL };
    if (path == NULL)
        return sound;

    nc__ensure_audio();
    if (!nc_audio_ready)
        return sound;

    int16_t *frames = NULL;
    uint64_t frame_count = 0;
    int channels = 0, sample_rate = 0;
    if (!nc__decode_file(path, &frames, &frame_count, &channels, &sample_rate))
        return sound;

    return nc__register_sound(frames, frame_count, channels, sample_rate);
}

NcSound nc_load_sound_from_pcm(const int16_t *samples, int frame_count,
                               int channels, int sample_rate)
{
    NcSound sound = { NULL };
    if (samples == NULL || frame_count <= 0 || channels <= 0 || channels > 32 || sample_rate <= 0 ||
        (size_t)frame_count > SIZE_MAX / sizeof(int16_t) / (size_t)channels)
    {
        nc_log(NC_LOG_ERROR, "nc_load_sound_from_pcm: invalid arguments");
        return sound;
    }

    nc__ensure_audio();
    if (!nc_audio_ready)
        return sound;

    // Copy: the caller may free its buffer right after the call.
    int16_t *frames = (int16_t *)malloc((size_t)frame_count * channels * sizeof(int16_t));
    if (frames == NULL)
    {
        nc_log(NC_LOG_ERROR, "nc_load_sound_from_pcm: out of memory");
        return sound;
    }
    memcpy(frames, samples, (size_t)frame_count * channels * sizeof(int16_t));

    return nc__register_sound(frames, (uint64_t)frame_count, channels, sample_rate);
}

void nc_unload_sound(NcSound sound)
{
    if (!nc__has_sound(sound))
        return;

    // Remove from the registry first.
    NcSoundData **link = &nc__sounds;
    while (*link != NULL && *link != sound.data)
        link = &(*link)->next;
    if (*link != NULL)
        *link = sound.data->next;

    nc__unload_sound_data(sound.data);
}

void nc_play_sound(NcSound sound)
{
    if (!nc__has_sound(sound))
        return;

    // Round-robin over the voice pool: overlapping copies play together,
    // and when the pool is exhausted the oldest voice is restarted.
    NcSoundData *data = sound.data;
    ma_sound *voice = &data->voices[data->voice_cursor];
    data->voice_cursor = (data->voice_cursor + 1) % NC_SOUND_MAX_VOICES;

    ma_sound_stop(voice);
    ma_sound_seek_to_pcm_frame(voice, 0);
    ma_sound_set_volume(voice, data->volume);
    ma_sound_set_pitch(voice, data->pitch);
    ma_sound_set_pan(voice, data->pan);
    ma_sound_start(voice);
}

void nc_stop_sound(NcSound sound)
{
    if (!nc__has_sound(sound))
        return;
    for (int i = 0; i < NC_SOUND_MAX_VOICES; i++)
        ma_sound_stop(&sound.data->voices[i]);
}

static void nc__apply_sound_params(NcSoundData *data)
{
    for (int i = 0; i < NC_SOUND_MAX_VOICES; i++)
    {
        ma_sound_set_volume(&data->voices[i], data->volume);
        ma_sound_set_pitch(&data->voices[i], data->pitch);
        ma_sound_set_pan(&data->voices[i], data->pan);
    }
}

void nc_set_sound_volume(NcSound sound, float volume)
{
    if (!nc__has_sound(sound))
        return;
    sound.data->volume = (volume < 0.0f) ? 0.0f : volume;
    nc__apply_sound_params(sound.data);
}

void nc_set_sound_pitch(NcSound sound, float pitch)
{
    if (!nc__has_sound(sound))
        return;
    sound.data->pitch = (pitch < 0.05f) ? 0.05f : pitch;
    nc__apply_sound_params(sound.data);
}

void nc_set_sound_pan(NcSound sound, float pan)
{
    if (!nc__has_sound(sound))
        return;
    if (pan < -1.0f)
        pan = -1.0f;
    if (pan > 1.0f)
        pan = 1.0f;
    sound.data->pan = pan;
    nc__apply_sound_params(sound.data);
}

//----------------------------------------------------------------------------------
// Music streaming
//----------------------------------------------------------------------------------

NcMusic nc_load_music(const char *path)
{
    NcMusic music = { NULL };
    if (path == NULL)
        return music;

    nc__ensure_audio();
    if (!nc_audio_ready)
        return music;

    NcMusicData *data = (NcMusicData *)calloc(1, sizeof(NcMusicData));
    if (data == NULL)
    {
        nc_log(NC_LOG_ERROR, "nc_load_music: out of memory");
        return music;
    }

    // MA_SOUND_FLAG_STREAM: read from disk in small chunks on the audio
    // thread instead of decoding the whole file up front.
    if (ma_sound_init_from_file(&nc_audio_engine, path, MA_SOUND_FLAG_STREAM,
                                NULL, NULL, &data->sound) != MA_SUCCESS)
    {
        nc_log(NC_LOG_ERROR, "nc_load_music: cannot open %s", path);
        free(data);
        return music;
    }

    data->loaded = true;
    data->next = nc__musics;
    nc__musics = data;
    music.data = data;
    nc_route_music(music, NC_BUS_MUSIC);
    return music;
}

void nc_unload_music(NcMusic music)
{
    if (!nc__has_music(music))
        return;

    NcMusicData **link = &nc__musics;
    while (*link != NULL && *link != music.data)
        link = &(*link)->next;
    if (*link != NULL)
        *link = music.data->next;

    ma_sound_uninit(&music.data->sound);
    free(music.data);
}

static NcMusicData *nc__music_data(NcMusic music)
{
    if (!nc__has_music(music) || !music.data->loaded || !nc_audio_ready)
        return NULL;
    return music.data;
}

void nc_play_music(NcMusic music)
{
    NcMusicData *data = nc__music_data(music);
    if (data == NULL)
        return;
    ma_sound_seek_to_second(&data->sound, 0);
    ma_sound_start(&data->sound);
    data->null_playing = true;
    data->pos_at_start = 0.0;
    data->clock_at_start = nc__audio_clock();
}

void nc_stop_music(NcMusic music)
{
    NcMusicData *data = nc__music_data(music);
    if (data == NULL)
        return;
    data->null_playing = false;
    data->pos_at_start = 0.0;
    data->clock_at_start = 0.0;
    ma_sound_stop(&data->sound);
    ma_sound_seek_to_second(&data->sound, 0);
}

void nc_pause_music(NcMusic music)
{
    NcMusicData *data = nc__music_data(music);
    if (data == NULL)
        return;
    data->pos_at_start = nc__music_clock_pos(data);
    data->clock_at_start = 0.0;
    data->null_playing = false;
    ma_sound_stop(&data->sound);
}

void nc_resume_music(NcMusic music)
{
    NcMusicData *data = nc__music_data(music);
    if (data == NULL)
        return;
    data->clock_at_start = nc__audio_clock();
    data->null_playing = true;
    ma_sound_start(&data->sound);
}

void nc_set_music_looping(NcMusic music, bool looping)
{
    NcMusicData *data = nc__music_data(music);
    if (data == NULL)
        return;
    ma_sound_set_looping(&data->sound, looping ? MA_TRUE : MA_FALSE);
}

void nc_set_music_volume(NcMusic music, float volume)
{
    NcMusicData *data = nc__music_data(music);
    if (data == NULL)
        return;
    ma_sound_set_volume(&data->sound, (volume < 0.0f) ? 0.0f : volume);
}

void nc_set_music_pitch(NcMusic music, float pitch)
{
    NcMusicData *data = nc__music_data(music);
    if (data == NULL)
        return;
    ma_sound_set_pitch(&data->sound, (pitch < 0.05f) ? 0.05f : pitch);
}

void nc_set_music_pan(NcMusic music, float pan)
{
    NcMusicData *data = nc__music_data(music);
    if (data == NULL)
        return;
    if (pan < -1.0f)
        pan = -1.0f;
    if (pan > 1.0f)
        pan = 1.0f;
    ma_sound_set_pan(&data->sound, pan);
}

bool nc_music_is_playing(NcMusic music)
{
    NcMusicData *data = nc__music_data(music);
    if (data == NULL)
        return false;
    if (nc_audio_null)
        return data->null_playing;
    return ma_sound_is_playing(&data->sound) == MA_TRUE;
}

float nc_get_music_time_played(NcMusic music)
{
    NcMusicData *data = nc__music_data(music);
    float seconds = 0.0f;
    if (data == NULL)
        return seconds;
    if (nc_audio_null)
    {
        // Silent null backend: the position is defined by when the
        // play/pause/seek calls happened (some systems - GitHub's
        // macOS runners - never deliver frames on this backend, so
        // miniaudio's cursor cannot be trusted there).
        double pos = nc__music_clock_pos(data);
        float lengthf = 0.0f;
        ma_sound_get_length_in_seconds(&data->sound, &lengthf);
        double length = (double)lengthf;
        if (length > 0.0)
        {
            if (ma_sound_is_looping(&data->sound))
                pos = fmod(pos, length);
            else if (pos > length)
                pos = length;
        }
        return (float)pos;
    }
    ma_sound_get_cursor_in_seconds(&data->sound, &seconds);
    return seconds;
}

float nc_get_music_time_length(NcMusic music)
{
    NcMusicData *data = nc__music_data(music);
    float seconds = 0.0f;
    if (data == NULL)
        return seconds;
    ma_sound_get_length_in_seconds(&data->sound, &seconds);
    return seconds;
}

void nc_seek_music(NcMusic music, float seconds)
{
    NcMusicData *data = nc__music_data(music);
    if (data == NULL)
        return;
    if (seconds < 0.0f)
        seconds = 0.0f;
    ma_sound_seek_to_second(&data->sound, (double)seconds);
    // Re-anchor the null backend's wall-clock position.
    data->pos_at_start = (double)seconds;
    data->clock_at_start = nc__audio_clock();
}

#ifdef NC_NATIVE
void nc__native_audio(bool paused)
{
    if (!nc_audio_ready)
        return;
    if (paused)
        ma_engine_stop(&nc_audio_engine);
    else
        ma_engine_start(&nc_audio_engine);
}
#endif
