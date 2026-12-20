// Mixer buses: one stereo node per NcBus, sitting between routed voices and
// the engine endpoint. Volume, mute and the optional user processor run on
// the audio thread; nc_bus_peak reads the post-volume peak from any thread.

typedef struct NcMixNode
{
    ma_node_base node;
    ma_spinlock lock;
    NcBusSettings settings;
    unsigned rate;
    float peak;
    bool attached;
} NcMixNode;

static NcMixNode nc__mix[NC_BUS_COUNT];

static bool nc__valid_bus(NcBus bus)
{
    return nc_audio_ready && (unsigned)bus < NC_BUS_COUNT && nc__mix[bus].attached;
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
        if (nc__mix[i].attached)
            ma_node_uninit(&nc__mix[i].node, NULL);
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
    for (int i = 0; i < NC_BUS_COUNT; i++)
    {
        NcMixNode *b = nc__mix + i;
        b->settings.volume = 1;
        b->rate = ma_engine_get_sample_rate(&nc_audio_engine);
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
