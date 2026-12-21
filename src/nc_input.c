/*
    nc_input.c - keyboard and mouse state

    Input is polled once per frame by nc_begin_drawing(). "pressed" and
    "released" are edges computed against the previous frame's state.
*/

#include "nc_internal.h"
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

#include "nc_desktop.inc"
#include "nc_controls.inc"
#include "nc_replay.inc"

// NcKey -> GLFW keycode. NC_KEY_NONE maps to -1 (unknown).
static const int nc__glfw_key_for[NC_KEY_COUNT] = {
    [NC_KEY_NONE]           = GLFW_KEY_UNKNOWN,
    [NC_KEY_A]              = GLFW_KEY_A,
    [NC_KEY_B]              = GLFW_KEY_B,
    [NC_KEY_C]              = GLFW_KEY_C,
    [NC_KEY_D]              = GLFW_KEY_D,
    [NC_KEY_E]              = GLFW_KEY_E,
    [NC_KEY_F]              = GLFW_KEY_F,
    [NC_KEY_G]              = GLFW_KEY_G,
    [NC_KEY_H]              = GLFW_KEY_H,
    [NC_KEY_I]              = GLFW_KEY_I,
    [NC_KEY_J]              = GLFW_KEY_J,
    [NC_KEY_K]              = GLFW_KEY_K,
    [NC_KEY_L]              = GLFW_KEY_L,
    [NC_KEY_M]              = GLFW_KEY_M,
    [NC_KEY_N]              = GLFW_KEY_N,
    [NC_KEY_O]              = GLFW_KEY_O,
    [NC_KEY_P]              = GLFW_KEY_P,
    [NC_KEY_Q]              = GLFW_KEY_Q,
    [NC_KEY_R]              = GLFW_KEY_R,
    [NC_KEY_S]              = GLFW_KEY_S,
    [NC_KEY_T]              = GLFW_KEY_T,
    [NC_KEY_U]              = GLFW_KEY_U,
    [NC_KEY_V]              = GLFW_KEY_V,
    [NC_KEY_W]              = GLFW_KEY_W,
    [NC_KEY_X]              = GLFW_KEY_X,
    [NC_KEY_Y]              = GLFW_KEY_Y,
    [NC_KEY_Z]              = GLFW_KEY_Z,
    [NC_KEY_ZERO]           = GLFW_KEY_0,
    [NC_KEY_ONE]            = GLFW_KEY_1,
    [NC_KEY_TWO]            = GLFW_KEY_2,
    [NC_KEY_THREE]          = GLFW_KEY_3,
    [NC_KEY_FOUR]           = GLFW_KEY_4,
    [NC_KEY_FIVE]           = GLFW_KEY_5,
    [NC_KEY_SIX]            = GLFW_KEY_6,
    [NC_KEY_SEVEN]          = GLFW_KEY_7,
    [NC_KEY_EIGHT]          = GLFW_KEY_8,
    [NC_KEY_NINE]           = GLFW_KEY_9,
    [NC_KEY_F1]             = GLFW_KEY_F1,
    [NC_KEY_F2]             = GLFW_KEY_F2,
    [NC_KEY_F3]             = GLFW_KEY_F3,
    [NC_KEY_F4]             = GLFW_KEY_F4,
    [NC_KEY_F5]             = GLFW_KEY_F5,
    [NC_KEY_F6]             = GLFW_KEY_F6,
    [NC_KEY_F7]             = GLFW_KEY_F7,
    [NC_KEY_F8]             = GLFW_KEY_F8,
    [NC_KEY_F9]             = GLFW_KEY_F9,
    [NC_KEY_F10]            = GLFW_KEY_F10,
    [NC_KEY_F11]            = GLFW_KEY_F11,
    [NC_KEY_F12]            = GLFW_KEY_F12,
    [NC_KEY_SPACE]          = GLFW_KEY_SPACE,
    [NC_KEY_ESCAPE]         = GLFW_KEY_ESCAPE,
    [NC_KEY_ENTER]          = GLFW_KEY_ENTER,
    [NC_KEY_TAB]            = GLFW_KEY_TAB,
    [NC_KEY_BACKSPACE]      = GLFW_KEY_BACKSPACE,
    [NC_KEY_INSERT]         = GLFW_KEY_INSERT,
    [NC_KEY_DELETE]         = GLFW_KEY_DELETE,
    [NC_KEY_RIGHT]          = GLFW_KEY_RIGHT,
    [NC_KEY_LEFT]           = GLFW_KEY_LEFT,
    [NC_KEY_DOWN]           = GLFW_KEY_DOWN,
    [NC_KEY_UP]             = GLFW_KEY_UP,
    [NC_KEY_PAGE_UP]        = GLFW_KEY_PAGE_UP,
    [NC_KEY_PAGE_DOWN]      = GLFW_KEY_PAGE_DOWN,
    [NC_KEY_HOME]           = GLFW_KEY_HOME,
    [NC_KEY_END]            = GLFW_KEY_END,
    [NC_KEY_CAPS_LOCK]      = GLFW_KEY_CAPS_LOCK,
    [NC_KEY_SCROLL_LOCK]    = GLFW_KEY_SCROLL_LOCK,
    [NC_KEY_NUM_LOCK]       = GLFW_KEY_NUM_LOCK,
    [NC_KEY_PRINT_SCREEN]   = GLFW_KEY_PRINT_SCREEN,
    [NC_KEY_PAUSE]          = GLFW_KEY_PAUSE,
    [NC_KEY_LEFT_SHIFT]     = GLFW_KEY_LEFT_SHIFT,
    [NC_KEY_LEFT_CONTROL]   = GLFW_KEY_LEFT_CONTROL,
    [NC_KEY_LEFT_ALT]       = GLFW_KEY_LEFT_ALT,
    [NC_KEY_LEFT_SUPER]     = GLFW_KEY_LEFT_SUPER,
    [NC_KEY_RIGHT_SHIFT]    = GLFW_KEY_RIGHT_SHIFT,
    [NC_KEY_RIGHT_CONTROL]  = GLFW_KEY_RIGHT_CONTROL,
    [NC_KEY_RIGHT_ALT]      = GLFW_KEY_RIGHT_ALT,
    [NC_KEY_RIGHT_SUPER]    = GLFW_KEY_RIGHT_SUPER,
    [NC_KEY_MENU]           = GLFW_KEY_MENU,
    [NC_KEY_APOSTROPHE]     = GLFW_KEY_APOSTROPHE,
    [NC_KEY_COMMA]          = GLFW_KEY_COMMA,
    [NC_KEY_MINUS]          = GLFW_KEY_MINUS,
    [NC_KEY_PERIOD]         = GLFW_KEY_PERIOD,
    [NC_KEY_SLASH]          = GLFW_KEY_SLASH,
    [NC_KEY_SEMICOLON]      = GLFW_KEY_SEMICOLON,
    [NC_KEY_EQUAL]          = GLFW_KEY_EQUAL,
    [NC_KEY_LEFT_BRACKET]   = GLFW_KEY_LEFT_BRACKET,
    [NC_KEY_BACKSLASH]      = GLFW_KEY_BACKSLASH,
    [NC_KEY_RIGHT_BRACKET]  = GLFW_KEY_RIGHT_BRACKET,
    [NC_KEY_GRAVE]          = GLFW_KEY_GRAVE_ACCENT,
    [NC_KEY_KP_ZERO]        = GLFW_KEY_KP_0,
    [NC_KEY_KP_ONE]         = GLFW_KEY_KP_1,
    [NC_KEY_KP_TWO]         = GLFW_KEY_KP_2,
    [NC_KEY_KP_THREE]       = GLFW_KEY_KP_3,
    [NC_KEY_KP_FOUR]        = GLFW_KEY_KP_4,
    [NC_KEY_KP_FIVE]        = GLFW_KEY_KP_5,
    [NC_KEY_KP_SIX]         = GLFW_KEY_KP_6,
    [NC_KEY_KP_SEVEN]       = GLFW_KEY_KP_7,
    [NC_KEY_KP_EIGHT]       = GLFW_KEY_KP_8,
    [NC_KEY_KP_NINE]        = GLFW_KEY_KP_9,
    [NC_KEY_KP_DECIMAL]     = GLFW_KEY_KP_DECIMAL,
    [NC_KEY_KP_DIVIDE]      = GLFW_KEY_KP_DIVIDE,
    [NC_KEY_KP_MULTIPLY]    = GLFW_KEY_KP_MULTIPLY,
    [NC_KEY_KP_SUBTRACT]    = GLFW_KEY_KP_SUBTRACT,
    [NC_KEY_KP_ADD]         = GLFW_KEY_KP_ADD,
    [NC_KEY_KP_ENTER]       = GLFW_KEY_KP_ENTER,
    [NC_KEY_KP_EQUAL]       = GLFW_KEY_KP_EQUAL,
};

// GLFW keycode -> NcKey (reverse of the table above), for the few cases where
// Nocturne itself receives raw GLFW codes.
int nc__key_from_glfw(int glfw_key)
{
    for (int i = 0; i < NC_KEY_COUNT; i++)
        if (nc__glfw_key_for[i] == glfw_key)
            return i;
    return NC_KEY_NONE;
}

void nc__input_init(void)
{
    nc__desktop_init();
    nc__gamepads_init();
}

void nc__input_shutdown(void)
{
    nc__tools_shutdown();
    nc__gamepads_shutdown();
    nc__desktop_shutdown();
    memset(&nc__tape, 0, sizeof nc__tape);
    memset(nc__actions, 0, sizeof nc__actions);
    nc__gestures = (NcGestures){0};
    nc__track = (NcContactTracker){0};
}

void nc__poll_input(void)
{
    if (!nc.ready)
        return;

    NcVec2 previous = nc_get_mouse_position();
#ifndef NC_NATIVE
    glfwPollEvents();
#endif
#if defined(NC_DESKTOP_INPUT) && defined(__linux__)
    nc__x11_touch_poll();
#endif
    nc__poll_tools();

    // "Previous" is the state the game last saw - the previous frame's
    // poll - and it is committed HERE, at the start of the frame. This
    // keeps pressed/released edges visible for the whole frame,
    // including code that runs after nc_end_drawing() (where the commit
    // used to happen, erasing the edge before it could be read).
    for (int i = 0; i < NC_KEY_COUNT; i++)
        nc.keys_previous[i] = nc.keys_current[i];
    for (int i = 0; i < NC_MOUSE_BUTTON_COUNT; i++)
        nc.mouse_previous[i] = nc.mouse_current[i];

#ifdef NC_NATIVE
    memset(nc.mouse_current, 0, sizeof nc.mouse_current);
    nc__native_input();
#else
    // Keyboard: ask the platform for the logical state of every key.
    for (int i = 0; i < NC_KEY_COUNT; i++)
    {
        int glfw_key = nc__glfw_key_for[i];
        if (glfw_key >= 0)
            nc.keys_current[i] = (glfwGetKey(nc.window, glfw_key) == GLFW_PRESS);
    }

    // Mouse buttons.
    static const int nc__glfw_mouse_for[NC_MOUSE_BUTTON_COUNT] = {
        [NC_MOUSE_BUTTON_LEFT]    = GLFW_MOUSE_BUTTON_LEFT,
        [NC_MOUSE_BUTTON_RIGHT]   = GLFW_MOUSE_BUTTON_RIGHT,
        [NC_MOUSE_BUTTON_MIDDLE]  = GLFW_MOUSE_BUTTON_MIDDLE,
        [NC_MOUSE_BUTTON_BACK]    = GLFW_MOUSE_BUTTON_4,
        [NC_MOUSE_BUTTON_FORWARD] = GLFW_MOUSE_BUTTON_5,
    };
    for (int i = 0; i < NC_MOUSE_BUTTON_COUNT; i++)
        nc.mouse_current[i] = (glfwGetMouseButton(nc.window, nc__glfw_mouse_for[i]) == GLFW_PRESS);

    // Mouse position in window coordinates.
    double x = 0.0, y = 0.0;
    glfwGetCursorPos(nc.window, &x, &y);
    nc.mouse_x = (float)x;
    nc.mouse_y = (float)y;

#endif
    // Wheel deltas accumulated since the previous poll become "this frame's"
    // movement; the accumulators restart from zero.
    nc.wheel_frame_y = nc.wheel_accum_y;
    nc.wheel_frame_x = nc.wheel_accum_x;
    nc.wheel_accum_y = 0.0f;
    nc.wheel_accum_x = 0.0f;
    nc__finish_input(previous);
}

void nc__glfw_scroll_callback(GLFWwindow *window, double xoffset, double yoffset)
{
    (void)window;
    nc.wheel_accum_y += (float)yoffset;
    nc.wheel_accum_x += (float)xoffset;
}

//----------------------------------------------------------------------------------
// Public queries
//----------------------------------------------------------------------------------

bool nc_key_down(NcKey key)
{
    if (key <= NC_KEY_NONE || key >= NC_KEY_COUNT || !nc.ready)
        return false;
    return nc.keys_current[key];
}

bool nc_key_up(NcKey key)
{
    return !nc_key_down(key);
}

bool nc_key_pressed(NcKey key)
{
    if (key <= NC_KEY_NONE || key >= NC_KEY_COUNT || !nc.ready)
        return false;
    return nc.keys_current[key] && !nc.keys_previous[key];
}

bool nc_key_released(NcKey key)
{
    if (key <= NC_KEY_NONE || key >= NC_KEY_COUNT || !nc.ready)
        return false;
    return !nc.keys_current[key] && nc.keys_previous[key];
}

float nc_get_mouse_x(void)
{
    return nc.ready ? nc.mouse_x : 0.0f;
}

float nc_get_mouse_y(void)
{
    return nc.ready ? nc.mouse_y : 0.0f;
}

NcVec2 nc_get_mouse_position(void)
{
    NcVec2 pos = { nc_get_mouse_x(), nc_get_mouse_y() };
    return pos;
}

void nc_set_mouse_position(float x, float y)
{
    nc__reset_delta = true;
#ifdef NC_NATIVE
    if (nc.ready)
        nc__native_pointer(x, y, nc.mouse_current[NC_MOUSE_BUTTON_LEFT]);
#else
    if (nc.ready)
        glfwSetCursorPos(nc.window, (double)x, (double)y);
#endif
}

void nc_show_cursor(bool visible)
{
#ifdef NC_NATIVE
    (void)visible;
#else
    nc__hidden = !visible;
    if (nc.ready && !nc__captured)
        glfwSetInputMode(nc.window, GLFW_CURSOR, visible ? GLFW_CURSOR_NORMAL : GLFW_CURSOR_HIDDEN);
#endif
}

float nc_get_mouse_wheel(void)
{
    return nc.ready ? nc.wheel_frame_y : 0.0f;
}

float nc_get_mouse_wheel_x(void)
{
    return nc.ready ? nc.wheel_frame_x : 0.0f;
}

bool nc_mouse_button_down(NcMouseButton button)
{
    if (button < 0 || button >= NC_MOUSE_BUTTON_COUNT || !nc.ready)
        return false;
    return nc.mouse_current[button];
}

bool nc_mouse_button_up(NcMouseButton button)
{
    return !nc_mouse_button_down(button);
}

bool nc_mouse_button_pressed(NcMouseButton button)
{
    if (button < 0 || button >= NC_MOUSE_BUTTON_COUNT || !nc.ready)
        return false;
    return nc.mouse_current[button] && !nc.mouse_previous[button];
}

bool nc_mouse_button_released(NcMouseButton button)
{
    if (button < 0 || button >= NC_MOUSE_BUTTON_COUNT || !nc.ready)
        return false;
    return !nc.mouse_current[button] && nc.mouse_previous[button];
}

int nc_get_touch_count(void)
{
    return nc.ready ? nc__tape.touch_count : 0;
}

bool nc_get_touch(int index, NcTouch *out)
{
    if (!out || index < 0 || index >= nc_get_touch_count())
        return false;
    *out = nc__tape.touches[index];
    return true;
}

void nc_set_lifecycle_callback(NcLifecycleCallback callback, void *user)
{
    nc.lifecycle = callback;
    nc.lifecycle_user = user;
}
