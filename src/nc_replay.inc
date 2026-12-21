// A recording is a caller-owned array of portable API values, not a dump
// of platform events or a file format. Live window events still pump during
// playback so close requests, resizing and independent tools continue to work.
static struct {
    NcInputFrame *record;
    const NcInputFrame *play;
    int count, limit;
    bool was_playing;
    NcTouch touches[NC_MAX_TOUCHES];
    int touch_count;
} nc__tape;

// Live IME composition is private to the OS during playback, including
// the last snapshot which remains readable after the tape stops.
const char *nc_ime_preedit(void) { return nc__tape.was_playing ? "" : nc__composition; }

bool nc_input_recording(void) { return nc__tape.record != NULL; }
bool nc_input_replaying(void) { return nc__tape.play != NULL; }
int nc_input_frame_count(void) { return nc__tape.count; }
void nc_stop_input(void)
{
    nc__tape.record = NULL;
    nc__tape.play = NULL;
}

bool nc_record_input(NcInputFrame *frames, int count)
{
    if (!nc.ready || !frames || count <= 0 || nc_input_recording() || nc_input_replaying())
        return false;
    nc__tape.record = frames;
    nc__tape.limit = count;
    nc__tape.count = 0;
    return true;
}

static bool nc__input_point(NcVec2 v) { return isfinite(v.x) && isfinite(v.y); }

bool nc_replay_input(const NcInputFrame *frames, int count)
{
    if (!nc.ready || !frames || count <= 0 || nc_input_recording() || nc_input_replaying())
        return false;
    for (int i = 0; i < count; ++i)
    {
        const NcInputFrame *f = &frames[i];
        if ((unsigned)f->touch_count > NC_MAX_TOUCHES || !nc__input_point(f->mouse) ||
            !nc__input_point(f->delta) || !nc__input_point(f->wheel) ||
            !isfinite(f->seconds) || f->seconds < 0 || !memchr(f->text, 0, sizeof f->text) ||
            !nc_utf8_valid(f->text))
            return false;
        for (int j = 0; j < f->touch_count; ++j)
        {
            if (!nc__input_point(f->touches[j].position))
                return false;
            for (int k = 0; k < j; ++k)
                if (f->touches[j].id == f->touches[k].id)
                    return false;
        }
        for (int p = 0; p < NC_MAX_GAMEPADS; ++p)
            if (f->pads[p].connected)
                for (int a = 0; a < NC_PAD_AXIS_COUNT; ++a)
                {
                    float v = f->pads[p].axes[a];
                    if (!isfinite(v) || v > 1 || v < (a < NC_PAD_AXIS_TRIGGER_LEFT ? -1 : 0))
                        return false;
                }
    }
    nc__tape.play = frames;
    nc__tape.limit = count;
    nc__tape.count = 0;
    return true;
}

static void nc__finish_input(NcVec2 previous)
{
    const NcInputFrame *play = nc__tape.play ? &nc__tape.play[nc__tape.count] : NULL;
    NcInputFrame *record = nc__tape.record ? &nc__tape.record[nc__tape.count] : NULL;
    bool reset = (play && nc__tape.count == 0) || (!play && nc__tape.was_playing);
    if (reset)
    {
        memset(nc.keys_previous, 0, sizeof nc.keys_previous);
        memset(nc.mouse_previous, 0, sizeof nc.mouse_previous);
        nc__reset_delta = true;
    }
    if (reset || (record && nc__tape.count == 0))
        nc__track = (NcContactTracker){0};
    nc__tape.was_playing = play != NULL;
    nc__free_events(&nc__events);
    nc__events = nc__pending;
    nc__pending = (NcInputEvents){0};
    if (play)
    {
        nc__free_events(&nc__events);
        memcpy(nc__events.text, play->text, sizeof play->text);
        memcpy(nc.keys_current, play->keys, sizeof play->keys);
        memcpy(nc.mouse_current, play->buttons, sizeof play->buttons);
        nc.mouse_x = play->mouse.x;
        nc.mouse_y = play->mouse.y;
        nc.wheel_frame_x = play->wheel.x;
        nc.wheel_frame_y = play->wheel.y;
    }
    nc__tape.touch_count = play ? play->touch_count : nc.touch_count;
    memcpy(nc__tape.touches, play ? play->touches : nc.touches,
           (size_t)nc__tape.touch_count * sizeof(NcTouch));
    if (nc__tape.touch_count)
    {
        nc.mouse_x = nc__tape.touches[0].position.x;
        nc.mouse_y = nc__tape.touches[0].position.y;
        nc.mouse_current[NC_MOUSE_BUTTON_LEFT] = true;
    }
    nc__delta = play ? play->delta : nc__reset_delta ? nc_vec2(0,0) :
                nc_vec2_sub(nc_get_mouse_position(), previous);
    nc__reset_delta = false;
    float dt = play ? play->seconds : nc.frame_time;
    nc__recognize(nc__tape.touches, nc__tape.touch_count, dt);
    if (record)
    {
        *record = (NcInputFrame){.mouse = {nc.mouse_x,nc.mouse_y}, .delta = nc__delta,
                                .wheel = {nc.wheel_frame_x,nc.wheel_frame_y},
                                .touch_count = nc.touch_count, .seconds = dt};
        memcpy(record->keys, nc.keys_current, sizeof record->keys);
        memcpy(record->buttons, nc.mouse_current, sizeof record->buttons);
        memcpy(record->touches, nc.touches, (size_t)nc.touch_count * sizeof(NcTouch));
        memcpy(record->text, nc__events.text, sizeof record->text);
    }
    nc__poll_gamepads(play ? play->pads : NULL, record ? record->pads : NULL, reset);
    nc__update_actions(reset);
    if ((play || record) && ++nc__tape.count == nc__tape.limit)
        nc_stop_input();
}
