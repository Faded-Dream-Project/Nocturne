// Frame-based gesture recognition. Match contacts by ID, never by their
// current array index: removing a finger can reorder the remaining ones.
typedef struct NcContactTracker {
    int count;
    int64_t first, second;
    NcVec2 start, last, span;
    float elapsed;
    bool drag, multi, mouse;
} NcContactTracker;

static NcContactTracker nc__track;
static NcGestures nc__gestures;

static void nc__recognize(const NcTouch *touch, int count, float dt)
{
    NcContactTracker *t = &nc__track;
    NcGestures *g = &nc__gestures;
    *g = (NcGestures){0};
    NcTouch mouse = {0, nc_get_mouse_position()};
    bool pointer = !count && nc_mouse_button_down(NC_MOUSE_BUTTON_LEFT) && !t->multi;
    if (pointer)
    {
        touch = &mouse;
        count = 1;
    }
    t->elapsed += dt;
    if (!count)
    {
        if (t->count == 1 && !t->multi)
        {
            g->position = t->mouse ? mouse.position : t->last;
            g->travel = nc_vec2_sub(g->position, t->start);
            float distance = nc_vec2_length(g->travel);
            g->active[NC_GESTURE_TAP] = !t->drag && distance < 8 && t->elapsed <= 0.3f;
            g->active[NC_GESTURE_SWIPE] = distance >= 40 && t->elapsed <= 0.5f;
        }
        *t = (NcContactTracker){0};
        return;
    }
    int a = 0, b = 1;
    if (t->count >= 2 && count >= 2)
    {
        for (int i = 0; i < count; ++i)
        {
            if (touch[i].id == t->first) a = i;
            if (touch[i].id == t->second) b = i;
        }
        if (a == b) { a = 0; b = 1; }
    }
    NcVec2 pos = touch[a].position;
    NcVec2 span = {0};
    if (count >= 2)
    {
        span = nc_vec2_sub(touch[b].position, pos);
        pos = nc_vec2_add(pos, nc_vec2_scale(span, 0.5f));
    }
    bool same = t->count && t->mouse == pointer && t->first == touch[a].id &&
                ((count == 1 && t->count == 1) ||
                 (count >= 2 && t->count >= 2 && t->second == touch[b].id));
    g->position = pos;
    if (!same)
    {
        t->start = pos;
        t->elapsed = 0;
        t->drag = false;
    }
    else
    {
        g->delta = nc_vec2_sub(pos, t->last);
        g->travel = nc_vec2_sub(pos, t->start);
        if (count == 1)
        {
            t->drag |= nc_vec2_length(g->travel) >= 8;
            g->active[NC_GESTURE_DRAG] = t->drag;
        }
        else
        {
            float length = nc_vec2_length(span), prior = nc_vec2_length(t->span);
            g->pinch = length - prior;
            if (length > 1 && prior > 1)
                g->rotation = atan2f(t->span.x * span.y - t->span.y * span.x,
                                     t->span.x * span.x + t->span.y * span.y);
            g->active[NC_GESTURE_PINCH] = fabsf(g->pinch) >= 0.01f;
            g->active[NC_GESTURE_ROTATE] = fabsf(g->rotation) >= 0.0001f;
        }
    }
    t->count = count;
    t->mouse = pointer;
    t->first = touch[a].id;
    if (count >= 2)
        t->second = touch[b].id;
    t->multi |= count >= 2;
    t->span = span;
    t->last = pos;
}

NcGestures nc_get_gestures(void) { return nc__gestures; }
bool nc_gesture(NcGesture g)
{
    return (unsigned)g < NC_GESTURE_COUNT && nc__gestures.active[g];
}

enum { NC_ACTION_LIMIT = 64, NC_BINDING_LIMIT = 8 };
typedef struct NcActionEntry {
    char name[64];
    NcBinding bindings[NC_BINDING_LIMIT];
    int count;
    float value;
    bool previous;
} NcActionEntry;

static NcActionEntry nc__actions[NC_ACTION_LIMIT];

static NcActionEntry *nc__find_action(NcActionEntry *table, const char *name)
{
    if (!name || !*name)
        return NULL;
    for (int i = 0; i < NC_ACTION_LIMIT; ++i)
        if (!strcmp(table[i].name, name))
            return &table[i];
    return NULL;
}

static bool nc__binding_valid(NcBinding b)
{
    if (b.code < 0 || b.gamepad < -1 || b.gamepad >= NC_MAX_GAMEPADS)
        return false;
    switch (b.type)
    {
    case NC_BIND_KEY: return b.code > NC_KEY_NONE && b.code < NC_KEY_COUNT;
    case NC_BIND_MOUSE: return b.code < NC_MOUSE_BUTTON_COUNT;
    case NC_BIND_GESTURE: return b.code < NC_GESTURE_COUNT;
    case NC_BIND_BUTTON: return b.code < NC_PAD_BUTTON_COUNT;
    case NC_BIND_AXIS: case NC_BIND_AXIS_POSITIVE: case NC_BIND_AXIS_NEGATIVE:
        return b.code < NC_PAD_AXIS_COUNT;
    default: return false;
    }
}

static bool nc__add_binding(NcActionEntry *table, const char *name, NcBinding b)
{
    if (!name || !*name || strlen(name) >= sizeof table->name ||
        strpbrk(name, " \t\r\n\v\f") || !nc_utf8_valid(name) || !nc__binding_valid(b))
        return false;
    NcActionEntry *entry = nc__find_action(table, name);
    if (!entry)
        for (int i = 0; i < NC_ACTION_LIMIT; ++i)
            if (!table[i].count)
            {
                entry = &table[i];
                strcpy(entry->name, name);
                break;
            }
    if (!entry)
        return false;
    for (int i = 0; i < entry->count; ++i)
    {
        NcBinding old = entry->bindings[i];
        if (old.type == b.type && old.code == b.code && old.gamepad == b.gamepad)
            return true;
    }
    if (entry->count == NC_BINDING_LIMIT)
        return false;
    entry->bindings[entry->count++] = b;
    return true;
}

bool nc_bind_action(const char *name, NcBinding b) { return nc__add_binding(nc__actions, name, b); }

bool nc_unbind_action(const char *name)
{
    NcActionEntry *a = nc__find_action(nc__actions, name);
    if (!a)
        return false;
    *a = (NcActionEntry){0};
    return true;
}

bool nc_action_binding(const char *name, int index, NcBinding *out)
{
    NcActionEntry *a = nc__find_action(nc__actions, name);
    if (!out || !a || index < 0 || index >= a->count)
        return false;
    *out = a->bindings[index];
    return true;
}

static float nc__binding_value(NcBinding b)
{
    if (b.type == NC_BIND_KEY) return nc_key_down((NcKey)b.code);
    if (b.type == NC_BIND_MOUSE) return nc_mouse_button_down((NcMouseButton)b.code);
    if (b.type == NC_BIND_GESTURE) return nc_gesture((NcGesture)b.code);
    float best = 0;
    for (int i = 0; i < NC_MAX_GAMEPADS; ++i)
    {
        if ((b.gamepad != -1 && b.gamepad != i) || !nc_gamepad_connected(i))
            continue;
        float value = b.type == NC_BIND_BUTTON ? (float)nc_gamepad_button_down(i, (NcGamepadButton)b.code)
                                              : nc_gamepad_axis(i, (NcGamepadAxis)b.code);
        if (b.type == NC_BIND_AXIS_POSITIVE) value = fmaxf(0, value);
        if (b.type == NC_BIND_AXIS_NEGATIVE) value = fmaxf(0, -value);
        if (fabsf(value) > fabsf(best)) best = value;
    }
    return best;
}

static void nc__update_actions(bool reset)
{
    for (int i = 0; i < NC_ACTION_LIMIT; ++i)
    {
        NcActionEntry *a = &nc__actions[i];
        a->previous = !reset && fabsf(a->value) >= 0.5f;
        a->value = 0;
        for (int j = 0; j < a->count; ++j)
        {
            float value = nc__binding_value(a->bindings[j]);
            if (fabsf(value) > fabsf(a->value))
                a->value = value;
        }
    }
}

float nc_action_value(const char *name)
{
    NcActionEntry *a = nc__find_action(nc__actions, name);
    return a ? a->value : 0;
}
bool nc_action_down(const char *name) { return fabsf(nc_action_value(name)) >= 0.5f; }
bool nc_action_pressed(const char *name)
{
    NcActionEntry *a = nc__find_action(nc__actions, name);
    return a && !a->previous && fabsf(a->value) >= 0.5f;
}
bool nc_action_released(const char *name)
{
    NcActionEntry *a = nc__find_action(nc__actions, name);
    return a && a->previous && fabsf(a->value) < 0.5f;
}

bool nc_save_actions(const char *path)
{
    FILE *f = path ? fopen(path, "w") : NULL;
    if (!f)
        return false;
    bool ok = fputs("NC_ACTIONS 1\n", f) >= 0;
    for (int i = 0; i < NC_ACTION_LIMIT && ok; ++i)
        for (int j = 0; j < nc__actions[i].count && ok; ++j)
        {
            NcBinding b = nc__actions[i].bindings[j];
            ok = fprintf(f, "%s %d %d %d\n", nc__actions[i].name, (int)b.type, b.code, b.gamepad) > 0;
        }
    return fclose(f) == 0 && ok;
}

bool nc_load_actions(const char *path)
{
    FILE *f = path ? fopen(path, "r") : NULL;
    if (!f)
        return false;
    NcActionEntry *table = calloc(NC_ACTION_LIMIT, sizeof *table);
    char line[128];
    bool ok = table && fgets(line, sizeof line, f) && (!strcmp(line, "NC_ACTIONS 1\n") || !strcmp(line, "NC_ACTIONS 1\r\n"));
    while (ok && fgets(line, sizeof line, f))
    {
        char name[64], extra;
        // Require separators even when a token reaches its field width.
        int type, code, gamepad;
        ok = strchr(line, '\n') && sscanf(line, "%63s%*[ \t]%5d%*[ \t]%5d%*[ \t]%5d %c", name, &type, &code, &gamepad, &extra) == 4 &&
             nc__add_binding(table, name, (NcBinding){(NcBindingType)type, code, gamepad});
    }
    ok = ok && !ferror(f);
    fclose(f);
    if (ok)
        memcpy(nc__actions, table, sizeof nc__actions);
    free(table);
    return ok;
}
