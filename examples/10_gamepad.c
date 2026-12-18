/*
    10_gamepad.c - gamepad inspector.

    Draws a gamepad that lights up as you press buttons and move sticks.
    Plug in a controller and press things; without one the example still
    runs and says so.
*/

#include "nocturne.h"

#include <stdio.h>
#include <string.h>

static double event_time = -10.0; // when the last connect/disconnect fired
static char event_text[48];       // "gamepad N connected/disconnected"

static void on_gamepad(int pad, bool connected)
{
    snprintf(event_text, sizeof(event_text),
             connected ? "gamepad %d connected" : "gamepad %d disconnected", pad);
    event_time = nc_get_time();
}

// Draw a small filled/outline circle pair used for buttons and thumbs.
static void button(float x, float y, float r, bool down, const char *label)
{
    nc_draw_circle(x, y, r, down ? NC_LIME : NC_COLOR(60, 55, 80, 255));
    nc_draw_circle_lines(x, y, r, 1.5f, nc_fade(NC_WHITE, 0.35f));
    int w = nc_measure_text(label, 10.0f);
    nc_draw_text(x - w * 0.5f, y - 5, NC_WHITE, "%s", label);
}

// Axis drawn as a cross with a moving dot.
static void stick(float cx, float cy, float x, float y, const char *label)
{
    nc_draw_rectangle_lines(cx - 36, cy - 36, 72, 72, 1.5f, NC_DARKGRAY);
    nc_draw_line(cx - 36, cy, cx + 36, cy, 1.0f, NC_DARKGRAY);
    nc_draw_line(cx, cy - 36, cx, cy + 36, 1.0f, NC_DARKGRAY);
    nc_draw_circle(cx + x * 30.0f, cy + y * 30.0f, 7.0f, NC_SKYBLUE);
    nc_draw_text(cx - 10, cy + 42, NC_GRAY, "%s", label);
}

static void trigger_bar(float x, float y, float value, const char *label)
{
    nc_draw_rectangle(x, y, 90, 10, NC_DARKGRAY);
    nc_draw_rectangle(x, y, 90.0f * value, 10, NC_ORANGE);
    nc_draw_text(x, y + 14, NC_GRAY, "%s", label);
}

int main(void)
{
    nc_open_window(640, 400, "Nocturne: gamepad");
    nc_set_target_fps(60);
    nc_set_gamepad_connect_callback(on_gamepad);

    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);

        // Find the first connected pad.
        int pad = -1;
        for (int i = 0; i < 16; i++)
        {
            if (nc_gamepad_connected(i))
            {
                pad = i;
                break;
            }
        }

        if (pad < 0)
        {
            nc_draw_text(190, 190, NC_GRAY, "no gamepad connected - plug one in");
        }
        else
        {
            const char *name = nc_gamepad_name(pad);
            nc_draw_text(20, 20, NC_WHITE, "pad %d: %s", pad, name ? name : "?");

            // Face buttons.
            button(420, 120, 16, nc_gamepad_button_down(pad, NC_PAD_BUTTON_A), "A");
            button(455, 90, 16, nc_gamepad_button_down(pad, NC_PAD_BUTTON_B), "B");
            button(385, 90, 16, nc_gamepad_button_down(pad, NC_PAD_BUTTON_X), "X");
            button(420, 60, 16, nc_gamepad_button_down(pad, NC_PAD_BUTTON_Y), "Y");

            // Shoulders and triggers.
            button(330, 45, 14, nc_gamepad_button_down(pad, NC_PAD_BUTTON_LEFT_SHOULDER), "L");
            button(470, 45, 14, nc_gamepad_button_down(pad, NC_PAD_BUTTON_RIGHT_SHOULDER), "R");
            trigger_bar(300, 75, nc_gamepad_axis(pad, NC_PAD_AXIS_TRIGGER_LEFT), "LT");
            trigger_bar(440, 75, nc_gamepad_axis(pad, NC_PAD_AXIS_TRIGGER_RIGHT), "RT");

            // Center cluster.
            button(400, 120, 10, nc_gamepad_button_down(pad, NC_PAD_BUTTON_BACK), "sel");
            button(400, 160, 10, nc_gamepad_button_down(pad, NC_PAD_BUTTON_START), "start");
            button(400, 200, 10, nc_gamepad_button_down(pad, NC_PAD_BUTTON_GUIDE), "guide");

            // Sticks.
            stick(200, 120, nc_gamepad_axis(pad, NC_PAD_AXIS_LEFT_X),
                  nc_gamepad_axis(pad, NC_PAD_AXIS_LEFT_Y),
                  nc_gamepad_button_down(pad, NC_PAD_BUTTON_LEFT_THUMB) ? "L3" : "L");
            stick(540, 200, nc_gamepad_axis(pad, NC_PAD_AXIS_RIGHT_X),
                  nc_gamepad_axis(pad, NC_PAD_AXIS_RIGHT_Y),
                  nc_gamepad_button_down(pad, NC_PAD_BUTTON_RIGHT_THUMB) ? "R3" : "R");

            // D-pad.
            float dx = 200, dy = 250;
            button(dx, dy - 24, 10, nc_gamepad_button_down(pad, NC_PAD_BUTTON_UP), "^");
            button(dx, dy + 24, 10, nc_gamepad_button_down(pad, NC_PAD_BUTTON_DOWN), "v");
            button(dx - 24, dy, 10, nc_gamepad_button_down(pad, NC_PAD_BUTTON_LEFT), "<");
            button(dx + 24, dy, 10, nc_gamepad_button_down(pad, NC_PAD_BUTTON_RIGHT), ">");

            // A live note of the current pressed button count.
            int pressed = 0;
            for (int b = 0; b < NC_PAD_BUTTON_COUNT; b++)
                pressed += nc_gamepad_button_down(pad, (NcGamepadButton)b);
            nc_draw_text(430, 250, NC_GRAY, "%d buttons held", pressed);
        }

        // A short flash when a pad arrives or leaves (from the callback).
        if (nc_get_time() - event_time < 2.0)
            nc_draw_text(20, 36, NC_LIME, "%s", event_text);

        nc_draw_text(10, 5, NC_WHITE, "gamepad - %d fps - ESC quits", nc_get_fps());
        nc_end_drawing();

        if (nc_key_pressed(NC_KEY_ESCAPE))
            nc_set_window_should_close(true);
    }

    nc_close_window();
    return 0;
}
