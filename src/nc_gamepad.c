// Mapped gamepads. Poll live and replay samples through the same edge and
// player-slot bookkeeping. Backend handles never enter recordings.
#include "nc_internal.h"
#include <math.h>
#include <stdio.h>
#ifdef NC_SDL3
#include <SDL3/SDL.h>
#endif

typedef struct NcPad {
    NcPadSample now, previous;
    char name[128];
#ifdef NC_SDL3
    SDL_Gamepad *device;
    SDL_JoystickID id;
#endif
} NcPad;

static NcPad nc__pads[NC_MAX_GAMEPADS];
static int nc__players[NC_MAX_GAMEPADS]; // stored index + 1, zero means free
static NcGamepadCallback nc__pad_callback;
static float nc__pad_deadzone = 0.15f;
static bool nc__pad_replay;
#ifdef NC_SDL3
static bool nc__sdl_pads;
#endif

static bool nc__valid_pad(int i) { return (unsigned)i < NC_MAX_GAMEPADS; }

void nc__gamepads_init(void)
{
#ifdef NC_SDL3
    nc__sdl_pads = SDL_InitSubSystem(SDL_INIT_GAMEPAD);
#endif
}

void nc__gamepads_shutdown(void)
{
#ifdef NC_SDL3
    if (nc__sdl_pads)
    {
        for (int i = 0; i < NC_MAX_GAMEPADS; ++i)
            if (nc__pads[i].device)
                SDL_CloseGamepad(nc__pads[i].device);
        SDL_QuitSubSystem(SDL_INIT_GAMEPAD);
        nc__sdl_pads = false;
    }
#endif
    memset(nc__pads, 0, sizeof nc__pads);
    memset(nc__players, 0, sizeof nc__players);
    nc__pad_replay = false;
    nc__pad_callback = NULL;
    nc__pad_deadzone = 0.15f;
}

#ifdef NC_SDL3
static void nc__discover_pads(void)
{
    // SDL instance IDs are not contiguous. Retain the same slot for each
    // device until removal, even when an earlier controller disconnects.
    SDL_PumpEvents();
    SDL_UpdateGamepads();
    int count = 0;
    SDL_JoystickID *ids = SDL_GetGamepads(&count);
    for (int j = 0; j < count; ++j)
    {
        int free_slot = -1;
        bool known = false;
        for (int i = 0; i < NC_MAX_GAMEPADS; ++i)
        {
            if (nc__pads[i].id == ids[j])
                known = true;
            if (!nc__pads[i].device && free_slot < 0)
                free_slot = i;
        }
        if (known || free_slot < 0)
            continue;
        NcPad *pad = &nc__pads[free_slot];
        pad->device = SDL_OpenGamepad(ids[j]);
        if (pad->device)
        {
            pad->id = ids[j];
            if (SDL_GamepadHasSensor(pad->device, SDL_SENSOR_GYRO))
                SDL_SetGamepadSensorEnabled(pad->device, SDL_SENSOR_GYRO, true);
        }
    }
    SDL_free(ids);
    SDL_FlushEvents(SDL_EVENT_GAMEPAD_AXIS_MOTION, SDL_EVENT_GAMEPAD_STEAM_HANDLE_UPDATED);
    SDL_FlushEvents(SDL_EVENT_JOYSTICK_AXIS_MOTION, SDL_EVENT_JOYSTICK_UPDATE_COMPLETE);
}

static const char *nc__sample_sdl_pad(NcPad *pad)
{
    static const SDL_GamepadButton buttons[] = {
        SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST,
        SDL_GAMEPAD_BUTTON_NORTH, SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER,
        SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START, SDL_GAMEPAD_BUTTON_GUIDE,
        SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK, SDL_GAMEPAD_BUTTON_DPAD_UP,
        SDL_GAMEPAD_BUTTON_DPAD_RIGHT, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT
    };
    if (!pad->device)
        return NULL;
    if (!SDL_GamepadConnected(pad->device))
    {
        SDL_CloseGamepad(pad->device);
        pad->device = NULL;
        pad->id = 0;
        return NULL;
    }
    pad->now.connected = true;
    for (int i = 0; i < NC_PAD_BUTTON_COUNT; ++i)
        pad->now.buttons[i] = SDL_GetGamepadButton(pad->device, buttons[i]);
    for (int i = 0; i < NC_PAD_AXIS_COUNT; ++i)
    {
        int value = SDL_GetGamepadAxis(pad->device, (SDL_GamepadAxis)i);
        pad->now.axes[i] = value / (value < 0 ? 32768.0f : 32767.0f);
    }
    return SDL_GetGamepadName(pad->device);
}
#endif

#ifndef NC_NATIVE
static const char *nc__sample_glfw_pad(int index, NcPadSample *sample)
{
    if (!glfwJoystickPresent(index))
        return NULL;
    sample->connected = true;
    GLFWgamepadstate state;
    if (!glfwGetGamepadState(index, &state))
        return glfwGetJoystickName(index);
    // NcGamepadButton and NcGamepadAxis follow GLFW's standard ordering.
    for (int i = 0; i < NC_PAD_BUTTON_COUNT; ++i)
        sample->buttons[i] = state.buttons[i] == GLFW_PRESS;
    for (int i = 0; i < NC_PAD_AXIS_COUNT; ++i)
        sample->axes[i] = i >= NC_PAD_AXIS_TRIGGER_LEFT ? (state.axes[i] + 1) * 0.5f : state.axes[i];
    return glfwGetGamepadName(index);
}
#endif

void nc__poll_gamepads(const NcPadSample *play, NcPadSample *record, bool reset)
{
    nc__pad_replay = play != NULL;
#ifdef NC_SDL3
    if (!play && nc__sdl_pads)
        nc__discover_pads();
#endif
    if (reset)
        memset(nc__players, 0, sizeof nc__players);
    for (int i = 0; i < NC_MAX_GAMEPADS; ++i)
    {
        NcPad *pad = &nc__pads[i];
        pad->previous = reset ? (NcPadSample){0} : pad->now;
        pad->now = (NcPadSample){0};
        const char *name = NULL;
        if (play)
        {
            if (play[i].connected)
                pad->now = play[i];
            name = "Replay";
        }
#ifdef NC_SDL3
        else if (nc__sdl_pads)
            name = nc__sample_sdl_pad(pad);
#endif
#ifndef NC_NATIVE
        else
            name = nc__sample_glfw_pad(i, &pad->now);
#endif
        if (!play)
            for (int a = 0; a < NC_PAD_AXIS_COUNT; ++a)
            {
                float v = pad->now.axes[a];
                bool stick = a < NC_PAD_AXIS_TRIGGER_LEFT;
                pad->now.axes[a] = !isfinite(v) || (stick && fabsf(v) < nc__pad_deadzone) ? 0 :
                                   nc_clamp(v, stick ? -1 : 0, 1);
            }
        if (record)
            record[i] = pad->now;
        if (pad->now.connected)
            snprintf(pad->name, sizeof pad->name, "%s", name ? name : "gamepad");
    }
    // Free disconnected players before assigning any newcomers.
    for (int i = 0; i < NC_MAX_GAMEPADS; ++i)
        if (nc__players[i] && !nc_gamepad_connected(nc__players[i] - 1))
            nc__players[i] = 0;
    for (int i = 0; i < NC_MAX_GAMEPADS; ++i)
    {
        NcPad *pad = &nc__pads[i];
        if (pad->now.connected == pad->previous.connected)
            continue;
        if (pad->now.connected)
            for (int p = 0; p < NC_MAX_GAMEPADS; ++p)
                if (!nc__players[p])
                {
                    nc__players[p] = i + 1;
                    break;
                }
        if (nc__pad_callback)
            nc__pad_callback(i, pad->now.connected);
    }
}

bool nc_update_gamepad_mappings(const char *text)
{
    if (!nc.ready || !text || !*text)
        return false;
#ifdef NC_SDL3
    if (nc__sdl_pads)
    {
        SDL_IOStream *io = SDL_IOFromConstMem(text, strlen(text));
        return io && SDL_AddGamepadMappingsFromIO(io, true) >= 0;
    }
#endif
#if !defined(NC_NATIVE) && !defined(__EMSCRIPTEN__)
    return glfwUpdateGamepadMappings(text) == GLFW_TRUE;
#else
    return false;
#endif
}

void nc_set_gamepad_connect_callback(NcGamepadCallback callback) { nc__pad_callback = callback; }
bool nc_gamepad_connected(int i) { return nc__valid_pad(i) && nc__pads[i].now.connected; }
const char *nc_gamepad_name(int i) { return nc_gamepad_connected(i) ? nc__pads[i].name : NULL; }

bool nc_gamepad_button_down(int i, NcGamepadButton b)
{
    return nc_gamepad_connected(i) && (unsigned)b < NC_PAD_BUTTON_COUNT && nc__pads[i].now.buttons[b];
}

bool nc_gamepad_button_up(int i, NcGamepadButton b) { return !nc_gamepad_button_down(i,b); }

bool nc_gamepad_button_pressed(int i, NcGamepadButton b)
{
    return nc_gamepad_button_down(i,b) && !nc__pads[i].previous.buttons[b];
}

bool nc_gamepad_button_released(int i, NcGamepadButton b)
{
    return nc__valid_pad(i) && (unsigned)b < NC_PAD_BUTTON_COUNT &&
           nc__pads[i].previous.buttons[b] && !nc_gamepad_button_down(i,b);
}

float nc_gamepad_axis(int i, NcGamepadAxis axis)
{
    return nc_gamepad_connected(i) && (unsigned)axis < NC_PAD_AXIS_COUNT ? nc__pads[i].now.axes[axis] : 0;
}

void nc_set_gamepad_deadzone(float value)
{
    if (isfinite(value))
        nc__pad_deadzone = nc_clamp(value, 0, 0.5f);
}

int nc_gamepad_count(void)
{
    int count = 0;
    for (int i = 0; i < NC_MAX_GAMEPADS; ++i)
        count += nc_gamepad_connected(i);
    return count;
}

int nc_player_gamepad(int player)
{
    return nc__valid_pad(player) ? nc__players[player] - 1 : -1;
}

bool nc_assign_gamepad(int player, int gamepad)
{
    if (!nc__valid_pad(player) || (gamepad != -1 && !nc_gamepad_connected(gamepad)))
        return false;
    for (int i = 0; i < NC_MAX_GAMEPADS; ++i)
        if (nc__players[i] == gamepad + 1)
            nc__players[i] = 0;
    nc__players[player] = gamepad + 1;
    return true;
}

bool nc_gamepad_rumble(int i, float low, float high, unsigned ms)
{
#ifdef NC_SDL3
    if (!nc__pad_replay && nc_gamepad_connected(i) && nc__pads[i].device &&
        low >= 0 && low <= 1 && high >= 0 && high <= 1)
        return SDL_RumbleGamepad(nc__pads[i].device, (Uint16)(low*65535), (Uint16)(high*65535), ms);
#else
    (void)i; (void)low; (void)high; (void)ms;
#endif
    return false;
}

bool nc_gamepad_gyro(int i, NcVec3 *out)
{
    if (!out)
        return false;
    *out = (NcVec3){0};
#ifdef NC_SDL3
    float v[3];
    if (!nc__pad_replay && nc_gamepad_connected(i) && nc__pads[i].device &&
        SDL_GetGamepadSensorData(nc__pads[i].device, SDL_SENSOR_GYRO, v, 3))
    {
        *out = nc_vec3(v[0],v[1],v[2]);
        return true;
    }
#else
    (void)i;
#endif
    return false;
}

int nc_gamepad_battery(int i)
{
    int percent = -1;
#ifdef NC_SDL3
    if (!nc__pad_replay && nc_gamepad_connected(i) && nc__pads[i].device)
        SDL_GetGamepadPowerInfo(nc__pads[i].device, &percent);
#else
    (void)i;
#endif
    return percent;
}
