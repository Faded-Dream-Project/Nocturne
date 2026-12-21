// Record a short performance and play the same input through the action map.
#include "nocturne.h"

enum { CAPACITY = 300 };
static NcInputFrame tape[CAPACITY];

int main(void)
{
    if (!nc_open_window(800, 450, "Nocturne - input recorder"))
        return 1;
    nc_bind_action("pulse", (NcBinding){NC_BIND_KEY, NC_KEY_SPACE, 0});
    nc_bind_action("pulse", (NcBinding){NC_BIND_BUTTON, NC_PAD_BUTTON_A, -1});
    nc_bind_action("pulse", (NcBinding){NC_BIND_GESTURE, NC_GESTURE_TAP, 0});
    int length = 0;
    while (!nc_window_should_close())
    {
        // Check before polling so the final recorded frame cannot run commands.
        bool playing = nc_input_replaying();
        bool recording = nc_input_recording();
        nc_begin_drawing();
        if (recording)
            length = nc_input_frame_count();
        if (!playing)
        {
            if (nc_key_pressed(NC_KEY_ESCAPE))
                nc_set_window_should_close(true);
            if (nc_key_pressed(NC_KEY_R))
            {
                if (recording)
                    nc_stop_input();
                else if (nc_record_input(tape, CAPACITY))
                    length = 0;
            }
            else if (!recording && length && nc_key_pressed(NC_KEY_P))
                nc_replay_input(tape, length);
        }

        nc_clear(NC_NOCTURNE);
        NcVec2 p = nc_get_mouse_position();
        NcGestures g = nc_get_gestures();
        NcColor color = playing ? NC_SKYBLUE : recording ? NC_ORANGE : NC_LIME;
        if (nc_gesture(NC_GESTURE_DRAG) || nc_gesture(NC_GESTURE_SWIPE))
            nc_draw_line(g.position.x - g.travel.x, g.position.y - g.travel.y,
                         g.position.x, g.position.y, 4, color);
        nc_draw_circle_lines(p.x, p.y, nc_action_down("pulse") ? 54 : 22, 4, color);
        if (nc_action_pressed("pulse"))
        {
            nc_draw_circle(p.x, p.y, 54, nc_fade(color, 0.4f));
            int pad = nc_player_gamepad(0);
            if (pad >= 0 && !playing)
                nc_gamepad_rumble(pad, 0.25f, 0.5f, 90);
        }
        nc_draw_text(24, 28, color, "%s   %d / %d frames",
                     playing ? "PLAY" : recording ? "REC" : "LIVE",
                     playing ? nc_input_frame_count() : length, playing ? length : CAPACITY);
        nc_draw_text(24, 60, NC_WHITE, "R record / stop    P play    Esc quit");
        nc_draw_text(24, 86, NC_WHITE, "Drag to draw. Tap, press Space or gamepad A to pulse.");
        nc_draw_text(24, 112, NC_SKYBLUE, "Pinch %.1f px    Rotation %.3f rad    Pads %d",
                     g.pinch, g.rotation, nc_gamepad_count());
        nc_end_drawing();
    }
    nc_close_window();
    return 0;
}
