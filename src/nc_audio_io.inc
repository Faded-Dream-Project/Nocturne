// Device enumeration is control-thread only. Miniaudio owns the returned
// arrays until the next enumeration; never retain pointers into them.
static ma_spinlock nc__device_lock;
static bool nc__device_event;
static unsigned nc__device_snapshot;

static void nc__device_notify(const ma_device_notification *event)
{
    if (event->type == ma_device_notification_type_stopped ||
        event->type == ma_device_notification_type_rerouted)
    {
        ma_spinlock_lock(&nc__device_lock);
        nc__device_event = true;
        ma_spinlock_unlock(&nc__device_lock);
    }
}

static ma_context *nc__active_context(void)
{
    return ma_engine_get_device(&nc_audio_engine)->pContext;
}

static int nc__devices(ma_context *ctx, bool capture, NcAudioDevice *out, int capacity,
                       const char *name, ma_device_id *id, unsigned *snapshot)
{
    ma_device_info *list = NULL;
    ma_uint32 count = 0;
    ma_result result = capture ? ma_context_get_devices(ctx, NULL, NULL, &list, &count)
                               : ma_context_get_devices(ctx, &list, &count, NULL, NULL);
    if (result != MA_SUCCESS || ctx->backend == ma_backend_null)
        return 0;
    for (ma_uint32 i = 0; i < count; ++i)
    {
        if (name && strcmp(name, list[i].name) == 0)
        {
            *id = list[i].id;
            return 1;
        }
        if (out && (int)i < capacity)
        {
            snprintf(out[i].name, sizeof out[i].name, "%s", list[i].name);
            out[i].is_default = list[i].isDefault != 0;
        }
        if (snapshot)
        {
            for (const char *p = list[i].name; *p; ++p)
                *snapshot = *snapshot * 33u + (unsigned char)*p;
            *snapshot = *snapshot * 33u + list[i].isDefault + 2u * capture;
        }
    }
    return name ? 0 : (int)count;
}

int nc_audio_devices(bool capture, NcAudioDevice *out, int capacity)
{
    if (nc_audio_ready && !nc_audio_null)
        return nc__devices(nc__active_context(), capture, out, capacity, NULL, NULL, NULL);
    ma_context temp;
    if (ma_context_init(NULL, 0, NULL, &temp) != MA_SUCCESS)
        return 0;
    int count = nc__devices(&temp, capture, out, capacity, NULL, NULL, NULL);
    ma_context_uninit(&temp);
    return count;
}

bool nc_audio_devices_changed(void)
{
    if (!nc_audio_ready)
        return false;
    unsigned snapshot = 5381;
    if (nc_audio_null)
        snapshot += (unsigned)nc_audio_devices(false, NULL, 0);
    else
    {
        nc__devices(nc__active_context(), false, NULL, 0, NULL, NULL, &snapshot);
        nc__devices(nc__active_context(), true, NULL, 0, NULL, NULL, &snapshot);
    }
    ma_spinlock_lock(&nc__device_lock);
    bool changed = nc__device_event || snapshot != nc__device_snapshot;
    nc__device_event = false;
    nc__device_snapshot = snapshot;
    ma_spinlock_unlock(&nc__device_lock);
    return changed;
}

unsigned nc_audio_sample_rate(void)
{
    return nc_audio_ready ? ma_engine_get_sample_rate(&nc_audio_engine) : 0;
}

static ma_device nc__mic;
static NcAudioCapture nc__capture;
static void *nc__capture_user;

static void nc__mic_frames(ma_device *device, void *out, const void *input, ma_uint32 count)
{
    (void)out;
    if (input)
        nc__capture(input, count, device->sampleRate, nc__capture_user);
}

bool nc_start_recording(const char *device, unsigned rate, NcAudioCapture capture, void *user)
{
    if (!nc_audio_ready || nc_audio_null || !capture || nc__capture ||
        (rate && (rate < 8000 || rate > 192000)))
        return false;
    ma_context *ctx = nc__active_context();
    ma_device_id id;
    if (device && !nc__devices(ctx, true, NULL, 0, device, &id, NULL))
        return false;
    ma_device_config config = ma_device_config_init(ma_device_type_capture);
    config.capture.pDeviceID = device ? &id : NULL;
    config.capture.format = ma_format_f32;
    config.capture.channels = 1;
    config.sampleRate = rate;
    config.dataCallback = nc__mic_frames;
    config.notificationCallback = nc__device_notify;
    if (ma_device_init(ctx, &config, &nc__mic) != MA_SUCCESS)
        return false;
    nc__capture = capture;
    nc__capture_user = user;
    if (ma_device_start(&nc__mic) == MA_SUCCESS)
        return true;
    nc_stop_recording();
    return false;
}

void nc_stop_recording(void)
{
    if (nc__capture)
    {
        ma_device_uninit(&nc__mic);
        nc__capture = NULL;
        nc__capture_user = NULL;
    }
}

typedef struct NcStreamData {
    ma_node_base node;
    NcAudioProcessor generate;
    void *user;
    unsigned rate;
    struct NcStreamData *next;
} NcStreamData;
static NcStreamData *nc__streams;

static void nc__generate(ma_node *node, const float **in, ma_uint32 *n_in,
                         float **out, ma_uint32 *n_out)
{
    (void)in;
    (void)n_in;
    NcStreamData *s = (NcStreamData *)node;
    memset(out[0], 0, *n_out * 2 * sizeof(float));
    s->generate(out[0], *n_out, s->rate, s->user);
}

NcAudioStream nc_open_audio_stream(NcBus bus, NcAudioProcessor generate, void *user)
{
    static const ma_node_vtable table = {nc__generate, NULL, 0, 1, 0};
    NcAudioStream stream = {0};
    if (!nc__valid_bus(bus) || !generate)
        return stream;
    NcStreamData *s = calloc(1, sizeof *s);
    if (!s)
        return stream;
    ma_uint32 stereo = 2;
    ma_node_config config = ma_node_config_init();
    config.vtable = &table;
    config.pOutputChannels = &stereo;
    s->generate = generate;
    s->user = user;
    s->rate = nc_audio_sample_rate();
    if (ma_node_init(ma_engine_get_node_graph(&nc_audio_engine), &config, NULL, &s->node) == MA_SUCCESS)
    {
        if (ma_node_attach_output_bus(&s->node, 0, &nc__mix[bus].node, 0) == MA_SUCCESS)
        {
            s->next = nc__streams;
            nc__streams = s;
            stream.data = s;
            return stream;
        }
        ma_node_uninit(&s->node, NULL);
    }
    free(s);
    return stream;
}

void nc_close_audio_stream(NcAudioStream stream)
{
    for (NcStreamData **link = &nc__streams; *link; link = &(*link)->next)
        if (*link == stream.data)
        {
            *link = stream.data->next;
            ma_node_uninit(&stream.data->node, NULL);
            free(stream.data);
            return;
        }
}
