// Mixer buses: one stereo node per NcBus, sitting between routed voices and
// the engine endpoint. Built-in filter, optional user processor, volume and
// mute run on the audio thread; nc_bus_peak reads the post-volume peak from
// any thread.

#include "nc_audio_fx.inc"

typedef struct NcMixNode
{
    ma_node_base node;
    ma_spinlock lock;
    NcBusFx fx;
    NcBusSettings settings;
    unsigned rate;
    float peak;
    bool attached;
    // Both filters are initialized when the buses open so live cutoff and q
    // changes only reinit coefficients, never allocate on the audio thread.
    ma_lpf2 lpf;
    ma_hpf2 hpf;
    bool lpf_ready;
    bool hpf_ready;
    NcBusFilter applied_filter;
    double applied_cutoff;
    double applied_q;
} NcMixNode;

static NcMixNode nc__mix[NC_BUS_COUNT];

static bool nc__valid_bus(NcBus bus)
{
    return nc_audio_ready && (unsigned)bus < NC_BUS_COUNT && nc__mix[bus].attached;
}

// Defense in depth for the audio thread: nc_set_bus() already rejects
// non-finite and out-of-range values. Keep the cutoff below Nyquist for the
// engine rate, which can differ from the sound's source rate.
static double nc__filter_cutoff(double cutoff, unsigned rate)
{
    double max = (double)rate * 0.45;
    if (max < 20.0)
        max = 20.0;
    if (!isfinite(cutoff) || cutoff < 20.0)
        cutoff = 20.0;
    if (cutoff > max)
        cutoff = max;
    return cutoff;
}

static double nc__filter_q(double q)
{
    if (!isfinite(q) || q < 0.1)
        return 0.1;
    if (q > 10.0)
        return 10.0;
    return q;
}

// miniaudio 0.11.26 has ma_lpf2_clear_cache() but no high-pass wrapper, so
// clear through the public biquad embedded in each filter.
static void nc__clear_filter(NcMixNode *b, NcBusFilter filter)
{
    if (filter == NC_BUS_FILTER_LOWPASS && b->lpf_ready)
        ma_biquad_clear_cache(&b->lpf.bq);
    else if (filter == NC_BUS_FILTER_HIGHPASS && b->hpf_ready)
        ma_biquad_clear_cache(&b->hpf.bq);
}

static void nc__apply_filter(NcMixNode *b, const NcBusSettings *s, float *stereo,
                             ma_uint32 frames)
{
    if (s->filter != NC_BUS_FILTER_LOWPASS && s->filter != NC_BUS_FILTER_HIGHPASS)
    {
        if (b->applied_filter != NC_BUS_FILTER_NONE)
        {
            nc__clear_filter(b, NC_BUS_FILTER_LOWPASS);
            nc__clear_filter(b, NC_BUS_FILTER_HIGHPASS);
            b->applied_filter = NC_BUS_FILTER_NONE;
        }
        return;
    }

    double cutoff = nc__filter_cutoff(s->cutoff, b->rate);
    double q = nc__filter_q(s->q);
    if (b->applied_filter != s->filter || b->applied_cutoff != cutoff ||
        b->applied_q != q)
    {
        bool switched = b->applied_filter != s->filter;
        if (s->filter == NC_BUS_FILTER_LOWPASS && b->lpf_ready)
        {
            if (switched)
                nc__clear_filter(b, NC_BUS_FILTER_LOWPASS);
            ma_lpf2_config config =
                ma_lpf2_config_init(ma_format_f32, 2, b->rate, cutoff, q);
            if (ma_lpf2_reinit(&config, &b->lpf) == MA_SUCCESS)
            {
                b->applied_filter = s->filter;
                b->applied_cutoff = cutoff;
                b->applied_q = q;
            }
            else
            {
                nc__clear_filter(b, NC_BUS_FILTER_LOWPASS);
                b->applied_filter = NC_BUS_FILTER_NONE;
            }
        }
        else if (s->filter == NC_BUS_FILTER_HIGHPASS && b->hpf_ready)
        {
            if (switched)
                nc__clear_filter(b, NC_BUS_FILTER_HIGHPASS);
            ma_hpf2_config config =
                ma_hpf2_config_init(ma_format_f32, 2, b->rate, cutoff, q);
            if (ma_hpf2_reinit(&config, &b->hpf) == MA_SUCCESS)
            {
                b->applied_filter = s->filter;
                b->applied_cutoff = cutoff;
                b->applied_q = q;
            }
            else
            {
                nc__clear_filter(b, NC_BUS_FILTER_HIGHPASS);
                b->applied_filter = NC_BUS_FILTER_NONE;
            }
        }
        else
        {
            // Only possible if the filter object is unavailable.
            b->applied_filter = NC_BUS_FILTER_NONE;
        }
    }

    if (b->applied_filter == NC_BUS_FILTER_LOWPASS)
        ma_lpf2_process_pcm_frames(&b->lpf, stereo, stereo, frames);
    else if (b->applied_filter == NC_BUS_FILTER_HIGHPASS)
        ma_hpf2_process_pcm_frames(&b->hpf, stereo, stereo, frames);
}

static void nc__mix_frames(ma_node *node, const float **inputs, ma_uint32 *in_count,
                           float **outputs, ma_uint32 *out_count)
{
    NcMixNode *b = (NcMixNode *)node;
    float *out = outputs[0];
    ma_uint32 frames = *out_count;
    ma_uint32 have = (inputs && inputs[0] && in_count) ? in_count[0] : 0;
    if (have > frames)
        have = frames;

    // Copy the settings so a concurrent nc_set_bus cannot change them
    // half-way through a block. The processor and user pointer belong to
    // the caller and must stay valid while audio runs (see nocturne.h).
    ma_spinlock_lock(&b->lock);
    NcBusSettings s = b->settings;
    ma_spinlock_unlock(&b->lock);

    for (ma_uint32 i = 0; i < frames * 2; i++)
        out[i] = i < have * 2 ? inputs[0][i] : 0;

    // Built-in filter before the user processor, so the callback can add
    // nonlinear shaping after filtering; volume and mute still come last.
    nc__apply_filter(b, &s, out, frames);
    nc__apply_fx(&b->fx, &s, out, frames);
    if (s.processor)
        s.processor(out, frames, b->rate, s.user);

    float peak = 0;
    for (ma_uint32 i = 0; i < frames * 2; i++)
    {
        // Mute after the processor, so the callback sees the signal but
        // the bus output (and its meter) goes silent.
        float value = (s.mute || !isfinite(out[i])) ? 0 : out[i] * s.volume;
        out[i] = value;
        float level = fabsf(value);
        if (level > peak)
            peak = level;
    }
    ma_spinlock_lock(&b->lock);
    if (peak > b->peak)
        b->peak = peak;
    ma_spinlock_unlock(&b->lock);
}

static void nc__close_buses(void)
{
    for (int i = 0; i < NC_BUS_COUNT; i++)
    {
        NcMixNode *b = nc__mix + i;
        // Detach from the graph first (waits for an in-flight block), then
        // release the filter buffers the audio thread was reading.
        if (b->attached)
            ma_node_uninit(&b->node, NULL);
        nc__fx_free(&b->fx);
        if (b->lpf_ready)
            ma_lpf2_uninit(&b->lpf, NULL);
        if (b->hpf_ready)
            ma_hpf2_uninit(&b->hpf, NULL);
    }
    memset(nc__mix, 0, sizeof nc__mix);
}

static bool nc__open_buses(void)
{
    static const ma_node_vtable table = {nc__mix_frames, NULL, 1, 1,
                                         MA_NODE_FLAG_CONTINUOUS_PROCESSING};
    ma_uint32 stereo = 2;
    ma_node_config conf = ma_node_config_init();
    conf.vtable = &table;
    conf.pInputChannels = &stereo;
    conf.pOutputChannels = &stereo;
    unsigned rate = ma_engine_get_sample_rate(&nc_audio_engine);
    if (rate == 0)
        rate = 48000;
    double init_cutoff = nc__filter_cutoff(1000.0, rate);
    for (int i = 0; i < NC_BUS_COUNT; i++)
    {
        NcMixNode *b = nc__mix + i;
        b->settings.volume = 1;
        b->rate = rate;
        if (!nc__fx_init(&b->fx, rate))
            goto fail;
        ma_lpf2_config lpf_config =
            ma_lpf2_config_init(ma_format_f32, 2, rate, init_cutoff, 0.707107);
        if (ma_lpf2_init(&lpf_config, NULL, &b->lpf) != MA_SUCCESS)
            goto fail;
        b->lpf_ready = true;
        ma_hpf2_config hpf_config =
            ma_hpf2_config_init(ma_format_f32, 2, rate, init_cutoff, 0.707107);
        if (ma_hpf2_init(&hpf_config, NULL, &b->hpf) != MA_SUCCESS)
            goto fail;
        b->hpf_ready = true;
        if (ma_node_init(ma_engine_get_node_graph(&nc_audio_engine), &conf, NULL, &b->node) !=
            MA_SUCCESS)
            goto fail;
        b->attached = true;
        if (ma_node_attach_output_bus(&b->node, 0, ma_engine_get_endpoint(&nc_audio_engine), 0) !=
            MA_SUCCESS)
            goto fail;
    }
    return true;
fail:
    nc__close_buses();
    return false;
}

bool nc_set_bus(NcBus bus, NcBusSettings settings)
{
    if (!nc__valid_bus(bus) || !isfinite(settings.volume) || settings.volume < 0 ||
        settings.volume > 4)
        return false;
    if (settings.filter != NC_BUS_FILTER_NONE && settings.filter != NC_BUS_FILTER_LOWPASS &&
        settings.filter != NC_BUS_FILTER_HIGHPASS)
        return false;
    if (settings.filter != NC_BUS_FILTER_NONE &&
        (!isfinite(settings.cutoff) || settings.cutoff < 20.0f || settings.cutoff > 20000.0f ||
         !isfinite(settings.q) || settings.q < 0.1f || settings.q > 10.0f))
        return false;
    if (!(settings.distortion >= 0 && settings.distortion <= 1 &&
          settings.pitch_semitones >= -12 && settings.pitch_semitones <= 12 &&
          settings.delay_seconds >= 0 && settings.delay_seconds <= 1 &&
          settings.delay_mix >= 0 && settings.delay_mix <= 1 &&
          settings.delay_feedback >= 0 && settings.delay_feedback <= 0.95f &&
          settings.reverb >= 0 && settings.reverb <= 1))
        return false;
    NcMixNode *b = nc__mix + bus;
    ma_spinlock_lock(&b->lock);
    b->settings = settings;
    ma_spinlock_unlock(&b->lock);
    return true;
}

float nc_bus_peak(NcBus bus)
{
    if (!nc__valid_bus(bus))
        return 0;
    NcMixNode *b = nc__mix + bus;
    ma_spinlock_lock(&b->lock);
    float peak = b->peak;
    b->peak = 0;
    ma_spinlock_unlock(&b->lock);
    return peak;
}

bool nc_route_sound(NcSound sound, NcBus bus)
{
    if (!nc__valid_bus(bus) || !nc__has_sound(sound))
        return false;
    for (int i = 0; i < NC_SOUND_MAX_VOICES; i++)
        if (ma_node_attach_output_bus(&sound.data->voices[i], 0, &nc__mix[bus].node, 0) !=
            MA_SUCCESS)
            return false;
    return true;
}

bool nc_route_music(NcMusic music, NcBus bus)
{
    return nc__valid_bus(bus) && nc__has_music(music) &&
           ma_node_attach_output_bus(&music.data->sound, 0, &nc__mix[bus].node, 0) == MA_SUCCESS;
}
