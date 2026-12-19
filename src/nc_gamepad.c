/*
    nc_gamepad.c - gamepad input

    GLFW maps controllers to a standard gamepad layout using its built-in
    database, so the same NcGamepadButton/NcGamepadAxis values work across
    pads. State is polled once per frame next to keyboard/mouse; connect and
    disconnect events arrive through a user callback.
*/

#include "nc_internal.h"

#include <stdio.h>
#include <string.h>

#define NC_MAX_GAMEPADS 16

typedef struct NcGamepadState {
    bool connected;
    char name[128];
    bool buttons_current[NC_PAD_BUTTON_COUNT];
    bool buttons_previous[NC_PAD_BUTTON_COUNT];
    float axes[NC_PAD_AXIS_COUNT];
} NcGamepadState;

static NcGamepadState nc__pads[NC_MAX_GAMEPADS];
static NcGamepadCallback nc__pad_callback = NULL;
static float nc__pad_deadzone = 0.15f;

#ifndef NC_NATIVE
// NcGamepadButton -> GLFW button id (same order by design; kept explicit
// so a reorder on either side is caught here).
static const int nc__pad_button_glfw[NC_PAD_BUTTON_COUNT] = {
    [NC_PAD_BUTTON_A] = GLFW_GAMEPAD_BUTTON_A,
    [NC_PAD_BUTTON_B] = GLFW_GAMEPAD_BUTTON_B,
    [NC_PAD_BUTTON_X] = GLFW_GAMEPAD_BUTTON_X,
    [NC_PAD_BUTTON_Y] = GLFW_GAMEPAD_BUTTON_Y,
    [NC_PAD_BUTTON_LEFT_SHOULDER] = GLFW_GAMEPAD_BUTTON_LEFT_BUMPER,
    [NC_PAD_BUTTON_RIGHT_SHOULDER] = GLFW_GAMEPAD_BUTTON_RIGHT_BUMPER,
    [NC_PAD_BUTTON_BACK] = GLFW_GAMEPAD_BUTTON_BACK,
    [NC_PAD_BUTTON_START] = GLFW_GAMEPAD_BUTTON_START,
    [NC_PAD_BUTTON_GUIDE] = GLFW_GAMEPAD_BUTTON_GUIDE,
    [NC_PAD_BUTTON_LEFT_THUMB] = GLFW_GAMEPAD_BUTTON_LEFT_THUMB,
    [NC_PAD_BUTTON_RIGHT_THUMB] = GLFW_GAMEPAD_BUTTON_RIGHT_THUMB,
    [NC_PAD_BUTTON_UP] = GLFW_GAMEPAD_BUTTON_DPAD_UP,
    [NC_PAD_BUTTON_RIGHT] = GLFW_GAMEPAD_BUTTON_DPAD_RIGHT,
    [NC_PAD_BUTTON_DOWN] = GLFW_GAMEPAD_BUTTON_DPAD_DOWN,
    [NC_PAD_BUTTON_LEFT] = GLFW_GAMEPAD_BUTTON_DPAD_LEFT,
};

// NcGamepadAxis -> GLFW axis id.
static const int nc__pad_axis_glfw[NC_PAD_AXIS_COUNT] = {
    [NC_PAD_AXIS_LEFT_X] = GLFW_GAMEPAD_AXIS_LEFT_X,
    [NC_PAD_AXIS_LEFT_Y] = GLFW_GAMEPAD_AXIS_LEFT_Y,
    [NC_PAD_AXIS_RIGHT_X] = GLFW_GAMEPAD_AXIS_RIGHT_X,
    [NC_PAD_AXIS_RIGHT_Y] = GLFW_GAMEPAD_AXIS_RIGHT_Y,
    [NC_PAD_AXIS_TRIGGER_LEFT] = GLFW_GAMEPAD_AXIS_LEFT_TRIGGER,
    [NC_PAD_AXIS_TRIGGER_RIGHT] = GLFW_GAMEPAD_AXIS_RIGHT_TRIGGER,
};

// GLFW joystick callback: arrival and removal, delivered inside
// nc_begin_drawing()'s event poll.
void nc__glfw_joystick_callback(int jid, int event)
{
    if (jid < 0 || jid >= NC_MAX_GAMEPADS)
        return;

    if (event == GLFW_CONNECTED)
    {
        // The pad becomes usable during the next poll_input.
        nc__pads[jid].connected = true;
        if (nc__pad_callback)
            nc__pad_callback(jid, true);
    }
    else
    {
        bool was = nc__pads[jid].connected;
        memset(&nc__pads[jid], 0, sizeof(NcGamepadState));
        if (nc__pad_callback && was)
            nc__pad_callback(jid, false);
    }
}

// Poll every pad; called from nc__poll_input.
void nc__poll_gamepads(void)
{
    // Same edge rule as keyboard/mouse in nc__poll_input(): commit the
    // previous state at the start of the frame so button edges remain
    // readable for the whole frame, after nc_end_drawing included.
    for (int i = 0; i < NC_MAX_GAMEPADS; i++)
        for (int b = 0; b < NC_PAD_BUTTON_COUNT; b++)
            nc__pads[i].buttons_previous[b] = nc__pads[i].buttons_current[b];

    for (int i = 0; i < NC_MAX_GAMEPADS; i++)
    {
        NcGamepadState *pad = &nc__pads[i];

        if (!glfwJoystickPresent(i))
        {
            if (pad->connected)
            {
                memset(pad, 0, sizeof(NcGamepadState));
                if (nc__pad_callback)
                    nc__pad_callback(i, false);
            }
            continue;
        }

        GLFWgamepadstate gs;
        if (!glfwGetGamepadState(i, &gs))
        {
            // Connected joystick without a known gamepad mapping: keep the
            // connection visible (name works), inputs idle.
            if (!pad->connected)
            {
                pad->connected = true;
                const char *name = glfwGetJoystickName(i);
                snprintf(pad->name, sizeof(pad->name), "%s",
                         name ? name : "gamepad");
                if (nc__pad_callback)
                    nc__pad_callback(i, true);
            }
            memset(pad->axes, 0, sizeof(pad->axes));
            for (int b = 0; b < NC_PAD_BUTTON_COUNT; b++)
                pad->buttons_current[b] = false;
            continue;
        }

        if (!pad->connected)
        {
            pad->connected = true;
            const char *name = glfwGetGamepadName(i);
            snprintf(pad->name, sizeof(pad->name), "%s",
                     name ? name : "gamepad");
            if (nc__pad_callback)
                nc__pad_callback(i, true);
        }

        for (int b = 0; b < NC_PAD_BUTTON_COUNT; b++)
            pad->buttons_current[b] = gs.buttons[nc__pad_button_glfw[b]] == GLFW_PRESS;

        for (int a = 0; a < NC_PAD_AXIS_COUNT; a++)
        {
            float value = gs.axes[nc__pad_axis_glfw[a]];

            if (a == NC_PAD_AXIS_TRIGGER_LEFT || a == NC_PAD_AXIS_TRIGGER_RIGHT)
            {
                // GLFW reports triggers in -1..1 (rest = -1); expose 0..1.
                value = (value + 1.0f) * 0.5f;
                if (value < 0.0f)
                    value = 0.0f;
            }
            else
            {
                // Deadzone on sticks: values inside the circle read as 0.
                float mag = value < 0.0f ? -value : value;
                if (mag < nc__pad_deadzone)
                    value = 0.0f;
            }
            pad->axes[a] = value;
        }
    }
}

#endif

//----------------------------------------------------------------------------------
// Public API
//----------------------------------------------------------------------------------

void nc_set_gamepad_connect_callback(NcGamepadCallback callback)
{
    nc__pad_callback = callback;
}

bool nc_gamepad_connected(int gamepad)
{
    if (gamepad < 0 || gamepad >= NC_MAX_GAMEPADS)
        return false;
    return nc__pads[gamepad].connected;
}

const char *nc_gamepad_name(int gamepad)
{
    if (gamepad < 0 || gamepad >= NC_MAX_GAMEPADS || !nc__pads[gamepad].connected)
        return NULL;
    return nc__pads[gamepad].name;
}

bool nc_gamepad_button_down(int gamepad, NcGamepadButton button)
{
    if (gamepad < 0 || gamepad >= NC_MAX_GAMEPADS)
        return false;
    if (button < 0 || button >= NC_PAD_BUTTON_COUNT)
        return false;
    return nc__pads[gamepad].buttons_current[button];
}

bool nc_gamepad_button_up(int gamepad, NcGamepadButton button)
{
    return !nc_gamepad_button_down(gamepad, button);
}

bool nc_gamepad_button_pressed(int gamepad, NcGamepadButton button)
{
    if (gamepad < 0 || gamepad >= NC_MAX_GAMEPADS)
        return false;
    if (button < 0 || button >= NC_PAD_BUTTON_COUNT)
        return false;
    return nc__pads[gamepad].buttons_current[button] &&
           !nc__pads[gamepad].buttons_previous[button];
}

bool nc_gamepad_button_released(int gamepad, NcGamepadButton button)
{
    if (gamepad < 0 || gamepad >= NC_MAX_GAMEPADS)
        return false;
    if (button < 0 || button >= NC_PAD_BUTTON_COUNT)
        return false;
    return !nc__pads[gamepad].buttons_current[button] &&
           nc__pads[gamepad].buttons_previous[button];
}

float nc_gamepad_axis(int gamepad, NcGamepadAxis axis)
{
    if (gamepad < 0 || gamepad >= NC_MAX_GAMEPADS)
        return 0.0f;
    if (axis < 0 || axis >= NC_PAD_AXIS_COUNT)
        return 0.0f;
    return nc__pads[gamepad].axes[axis];
}

void nc_set_gamepad_deadzone(float deadzone)
{
    if (deadzone < 0.0f)
        deadzone = 0.0f;
    if (deadzone > 0.5f)
        deadzone = 0.5f;
    nc__pad_deadzone = deadzone;
}
