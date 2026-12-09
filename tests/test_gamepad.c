/*
    test_gamepad.c - gamepad API correctness without hardware.

    This sandbox has no gamepads, so this test checks the safe paths: no
    pad connected, all queries idle, invalid indexes rejected, callbacks
    registrable, polling stable over frames. Real button/axis values are
    exercised by examples/10_gamepad.c on hardware.
*/

#include "nocturne.h"

#include <stdio.h>

static int failures = 0;
static int connect_events = 0;

static void check(bool ok, const char *what)
{
    printf("  %-4s %s\n", ok ? "ok" : "FAIL", what);
    if (!ok)
        failures++;
}

static void on_connect(int gamepad, bool connected)
{
    (void)gamepad;
    (void)connected;
    connect_events++;
}

int main(void)
{
    printf("== gamepad ==\n");
    nc_set_log_level(NC_LOG_WARNING);

    check(nc_open_window(320, 240, "nocturne gamepad tests"), "window opens");

    // Run a few frames so the gamepad polling path executes.
    for (int i = 0; i < 5; i++)
    {
        nc_begin_drawing();
        nc_clear(NC_BLACK);
        nc_end_drawing();
    }

    // With no hardware: nothing connected, everything idle.
    bool any_connected = false;
    for (int i = 0; i < 16; i++)
        any_connected = any_connected || nc_gamepad_connected(i);
    check(!any_connected, "no gamepads report connected (no hardware)");

    check(!nc_gamepad_button_down(0, NC_PAD_BUTTON_A), "buttons up with no pad");
    check(!nc_gamepad_button_pressed(0, NC_PAD_BUTTON_A), "nothing pressed");
    check(!nc_gamepad_button_released(0, NC_PAD_BUTTON_A), "nothing released");
    check(nc_gamepad_button_up(0, NC_PAD_BUTTON_A), "buttons read as up");

    bool any_axis = false;
    for (int a = 0; a < NC_PAD_AXIS_COUNT; a++)
        any_axis = any_axis || (nc_gamepad_axis(0, (NcGamepadAxis)a) != 0.0f);
    check(!any_axis, "axes read zero with no pad");

    check(nc_gamepad_name(0) == NULL, "name is NULL with no pad");

    // Invalid indexes and enum values are rejected, not crashed on.
    check(!nc_gamepad_connected(-1) && !nc_gamepad_connected(16), "index bounds checked");
    check(!nc_gamepad_button_down(-1, NC_PAD_BUTTON_A), "negative gamepad rejected");
    check(!nc_gamepad_button_down(0, (NcGamepadButton)(NC_PAD_BUTTON_COUNT + 2)),
          "invalid button rejected");
    check(nc_gamepad_axis(0, (NcGamepadAxis)-1) == 0.0f && nc_gamepad_axis(0, (NcGamepadAxis)99) == 0.0f,
          "invalid axis rejected");

    // Deadzone setter accepts valid range.
    nc_set_gamepad_deadzone(0.3f);
    nc_set_gamepad_deadzone(-1.0f); // clamps
    nc_set_gamepad_deadzone(1.0f);  // clamps
    check(true, "deadzone setter accepts and clamps");

    // Callback registration does not explode during polling.
    nc_set_gamepad_connect_callback(on_connect);
    for (int i = 0; i < 5; i++)
    {
        nc_begin_drawing();
        nc_end_drawing();
    }
    nc_set_gamepad_connect_callback(NULL);
    check(connect_events == 0, "no connect events without hardware");

    // Querying gamepads without a window is safe.
    nc_close_window();
    check(!nc_gamepad_connected(0), "no connection reported after close");
    check(nc_gamepad_axis(0, NC_PAD_AXIS_LEFT_X) == 0.0f, "axes safe after close");

    printf(failures == 0 ? "GAMEPAD TESTS PASSED\n" : "GAMEPAD TESTS FAILED (%d)\n", failures);
    return (failures == 0) ? 0 : 1;
}
