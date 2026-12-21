// Deterministic input integration tests. No physical input devices needed.
#include "nocturne.h"
#include "test_paths.h"
#include <math.h>
#include <stdio.h>
#include <string.h>
#define GLFW_INCLUDE_NONE
#include "../third_party/glfw/include/GLFW/glfw3.h"
#ifdef NC_SDL3
#include <SDL3/SDL.h>
#endif

static int failures;
static void check(bool ok, const char *what)
{
    printf("  %s %s\n", ok ? "ok" : "FAIL", what);
    failures += !ok;
}

static void frame(void)
{
    nc_begin_drawing();
    nc_clear(NC_NOCTURNE);
    nc_end_drawing();
}

static void actions(void)
{
    const char *path = NC_TEST_DIR "nc_test_actions.txt";
    NcBinding key = {NC_BIND_KEY, NC_KEY_SPACE, 0};
    NcBinding pad = {NC_BIND_BUTTON, NC_PAD_BUTTON_A, -1};
    NcBinding out;
    check(nc_bind_action("jump", key) && nc_bind_action("jump", key) && nc_bind_action("jump", pad) &&
          nc_action_binding("jump", 1, &out) && out.type == NC_BIND_BUTTON &&
          !nc_action_binding("jump", 2, &out), "multiple bindings, no duplicate entries");
    check(!nc_bind_action("bad name", key) && !nc_bind_action("bad\vname", key) && !nc_bind_action(NULL, key) &&
          !nc_bind_action("bad", (NcBinding){NC_BIND_KEY,NC_KEY_COUNT,0}) &&
          !nc_bind_action("bad", (NcBinding){NC_BIND_AXIS,0,16}), "invalid bindings rejected");
    check(nc_bind_action("left", (NcBinding){NC_BIND_AXIS_NEGATIVE, NC_PAD_AXIS_LEFT_X, 4}) &&
          nc_bind_action("move", (NcBinding){NC_BIND_AXIS, NC_PAD_AXIS_LEFT_X, -1}) &&
          nc_bind_action("fire", (NcBinding){NC_BIND_MOUSE, NC_MOUSE_BUTTON_LEFT, 0}) &&
          nc_bind_action("tap", (NcBinding){NC_BIND_GESTURE, NC_GESTURE_TAP, 0}), "axis, mouse and gesture bindings");
    check(nc_save_actions(path) && nc_unbind_action("jump") && !nc_action_binding("jump",0,&out) &&
          nc_load_actions(path) && nc_action_binding("jump",0,&out) && out.code == NC_KEY_SPACE,
          "save and restore bindings");
    FILE *f = fopen(path, "w");
    if (f)
    {
        fputs("NC_ACTIONS 1\nother 0 1 0\nbroken 99 0 0\n", f);
        fclose(f);
    }
    check(f && !nc_load_actions(path) && nc_action_binding("jump",0,&out) &&
          !nc_action_binding("other",0,&out), "invalid file leaves old mapping intact");
    f = fopen(path, "wb");
    if (f)
    {
        fputs("NC_ACTIONS 1\r\nother 000001 0\r\n", f);
        fclose(f);
    }
    check(f && !nc_load_actions(path) && nc_action_binding("jump",0,&out),
          "missing field separator rejected");
    remove(path);

    NcInputFrame input[4] = {0};
    input[0].keys[NC_KEY_SPACE] = true;
    input[0].pads[4].connected = input[0].pads[7].connected = true;
    input[0].pads[4].axes[NC_PAD_AXIS_LEFT_X] = -0.75f;
    input[0].mouse = nc_vec2(22,33);
    input[0].delta = nc_vec2(2,-4);
    input[0].wheel = nc_vec2(-1,3);
    input[0].buttons[NC_MOUSE_BUTTON_LEFT] = true;
    strcpy(input[0].text, "a\xC3\xA9\xF0\x9F\x8C\x9F");
    input[1].pads[7].connected = true;
    input[1].pads[7].buttons[NC_PAD_BUTTON_A] = true;
    input[1].mouse = input[0].mouse;
    input[2].pads[7].connected = true;
    input[3].keys[NC_KEY_J] = true;
    check(nc_replay_input(input,4) && !nc_record_input(input,1), "replay takes exclusive ownership");
    frame();
    check(nc_action_pressed("jump") && nc_key_pressed(NC_KEY_SPACE) && nc_action_pressed("fire") &&
          nc_action_down("left") && nc_action_value("move") == -0.75f, "mapped keyboard, mouse and signed axes");
    check(nc_get_mouse_x() == 22 && nc_get_mouse_delta().y == -4 && nc_get_mouse_wheel() == 3 &&
          nc_get_mouse_wheel_x() == -1 && !strcmp(nc_text_input(), input[0].text), "pointer, wheel and UTF-8 snapshot");
    check(nc_gamepad_count() == 2 && nc_player_gamepad(0) == 4 && nc_player_gamepad(1) == 7 &&
          nc_assign_gamepad(3,7) && nc_player_gamepad(1) == -1 && nc_player_gamepad(3) == 7,
          "stable player slots and reassignment");
    NcVec3 gyro;
    check(!nc_gamepad_rumble(4,1,1,10) && !nc_gamepad_gyro(4,&gyro) && nc_gamepad_battery(4) == -1,
          "replay never operates live controllers");
    frame();
    check(nc_action_down("jump") && !nc_action_pressed("jump") && !nc_action_released("jump") &&
          nc_key_released(NC_KEY_SPACE) && nc_gamepad_button_pressed(7,NC_PAD_BUTTON_A),
          "switch binding without a duplicate edge");
    check(nc_player_gamepad(0) == -1 && nc_player_gamepad(3) == 7 && nc_action_pressed("tap") &&
          !*nc_text_input() && nc_get_mouse_wheel() == 0, "disconnect and single-frame values");
    frame();
    check(nc_action_released("jump") && !nc_action_down("jump") && nc_gamepad_button_released(7,NC_PAD_BUTTON_A),
          "release after final binding");
    key.code = NC_KEY_J;
    check(nc_unbind_action("jump") && nc_bind_action("jump",key), "runtime rebind");
    frame();
    check(nc_action_pressed("jump") && !nc_input_replaying() && nc_input_frame_count() == 4,
          "last frame available after automatic replay stop");
    input[0].touch_count = NC_MAX_TOUCHES + 1;
    check(!nc_replay_input(input,1), "invalid touch count rejected");
    input[0].touch_count = 2;
    check(!nc_replay_input(input,1), "duplicate contact IDs rejected");
    input[0].touch_count = 0;
    memset(input[0].text, 'a', sizeof input[0].text);
    check(!nc_replay_input(input,1), "unterminated replay text rejected");
    input[0].text[0] = 0;
    input[0].pads[4].axes[0] = NAN;
    check(!nc_replay_input(input,1), "invalid controller sample rejected");
}

static void gestures(void)
{
    NcInputFrame input[9] = {0};
    for (int i = 0; i < 9; ++i)
        input[i].seconds = 0.05f;
    input[0].touch_count = input[1].touch_count = 1;
    input[0].touches[0] = (NcTouch){42,{20,20}};
    input[1].touches[0] = (NcTouch){42,{92,20}};
    input[3].touch_count = input[4].touch_count = 2;
    input[3].touches[0] = (NcTouch){1,{0,0}};
    input[3].touches[1] = (NcTouch){2,{20,0}};
    input[4].touches[0] = (NcTouch){2,{0,30}};
    input[4].touches[1] = (NcTouch){1,{0,0}};
    input[5].touch_count = 1;
    input[5].touches[0] = input[4].touches[0];
    input[7].touch_count = 1;
    input[7].touches[0] = input[0].touches[0];
    check(nc_replay_input(input,9), "touch sequence starts");
    frame();
    NcTouch touch;
    check(nc_get_touch(0,&touch) && touch.id == 42 && nc_mouse_button_pressed(NC_MOUSE_BUTTON_LEFT),
          "primary contact drives pointer");
    frame();
    check(nc_gesture(NC_GESTURE_DRAG) && nc_get_gestures().delta.x == 72, "drag threshold and delta");
    frame();
    check(nc_gesture(NC_GESTURE_SWIPE) && !nc_gesture(NC_GESTURE_TAP) && nc_get_gestures().travel.x == 72,
          "swipe on release");
    frame();
    frame();
    check(nc_gesture(NC_GESTURE_PINCH) && nc_gesture(NC_GESTURE_ROTATE) &&
          nc_get_gestures().pinch == 10 && fabsf(nc_get_gestures().rotation - 1.570796f) < 0.001f,
          "rotation and pinch follow IDs after reordering");
    frame();
    frame();
    check(!nc_gesture(NC_GESTURE_TAP) && !nc_gesture(NC_GESTURE_SWIPE), "multitouch release is not a tap");
    frame();
    frame();
    check(nc_action_pressed("tap"), "tap maps to an action");
}

static void events(void)
{
    NcInputFrame tape[2];
    check(nc_record_input(tape,2), "recording starts");
    GLFWwindow *w = glfwGetCurrentContext(); // no GL context on Vulkan
    if (w)
    {
        GLFWcharfun text = glfwSetCharCallback(w,NULL);
        GLFWdropfun drop = glfwSetDropCallback(w,NULL);
        glfwSetCharCallback(w,text);
        glfwSetDropCallback(w,drop);
        check(text && drop, "desktop event callbacks installed");
        if (text && drop)
        {
            text(w,0x1f31f);
            text(w,0xd800);
            char path[] = "island.tmx";
            const char *paths[] = {path};
            drop(w,1,paths);
            path[0] = 'X';
        }
    }
    frame();
    if (w)
        check(!strcmp(nc_text_input(),"\xf0\x9f\x8c\x9f") && nc_dropped_file_count() == 1 &&
              !strcmp(nc_dropped_file(0),"island.tmx"), "UTF-8 commit and copied drop path");
    frame();
    check(!nc_input_recording() && nc_input_frame_count() == 2 && !nc_dropped_file(0), "bounded recording and drop lifetime");
    check(nc_replay_input(tape,2), "recorded frames replay");
    frame();
    check(!strcmp(nc_text_input(),tape[0].text) && !nc_dropped_file(0), "replay restores text but not file paths");
    nc_stop_input();
    check(!nc_input_replaying() && nc_input_frame_count() == 1, "manual replay stop");
    check(!nc_capture_mouse(false,true) && !nc_set_clipboard_text("\xc0\x80"), "invalid raw mode and UTF-8 rejected");
    check(nc_capture_mouse(true,nc_raw_mouse_supported()) && nc_capture_mouse(false,false), "cursor capture and restore");
    NcImage cursor = nc_gen_image_color(16,16,NC_ORANGE);
    check(!nc_set_custom_cursor(cursor,16,0) && nc_set_custom_cursor(cursor,1,1) &&
          nc_set_custom_cursor((NcImage){0},0,0), "custom cursor bounds, install and reset");
    nc_unload_image(cursor);
}

#ifdef NC_SDL3
static bool rumbled;
static bool SDLCALL rumble(void *user, Uint16 low, Uint16 high)
{
    (void)user;
    rumbled |= low > 0 && high > 0;
    return true;
}
static bool SDLCALL enable_sensor(void *user, bool on)
{
    (void)user; (void)on;
    return true;
}
static void extended(void)
{
    SDL_VirtualJoystickDesc desc;
    SDL_INIT_INTERFACE(&desc);
    desc.type = SDL_JOYSTICK_TYPE_GAMEPAD;
    desc.name = "Nocturne test pad";
    desc.nbuttons = 16;
    desc.naxes = 6;
    desc.Rumble = rumble;
    SDL_VirtualJoystickSensorDesc sensor = {SDL_SENSOR_GYRO, 60};
    desc.SetSensorsEnabled = enable_sensor;
    desc.nsensors = 1;
    desc.sensors = &sensor;
    SDL_JoystickID id = SDL_AttachVirtualJoystick(&desc);
    frame();
    SDL_Joystick *js = SDL_GetJoystickFromID(id);
    int pad = -1;
    for (int i = 0; i < NC_MAX_GAMEPADS; ++i)
        if (nc_gamepad_name(i) && !strcmp(nc_gamepad_name(i), desc.name))
            pad = i;
    check(id && js && pad >= 0, "virtual gamepad connected");
    if (js && pad >= 0)
    {
        SDL_SetJoystickVirtualButton(js, SDL_GAMEPAD_BUTTON_SOUTH, true);
        SDL_SetJoystickVirtualAxis(js, SDL_GAMEPAD_AXIS_LEFTX, 24576);
        float sample[] = {0.25f,1,2};
        SDL_SendJoystickVirtualSensorData(js,SDL_SENSOR_GYRO,1,sample,3);
        frame();
        NcVec3 rate;
        check(nc_gamepad_button_pressed(pad,NC_PAD_BUTTON_A) && nc_gamepad_axis(pad,0) > 0.7f, "mapped SDL3 button and axis");
        check(nc_gamepad_gyro(pad,&rate) && rate.z == 2, "virtual controller gyro");
        check(nc_gamepad_rumble(pad,0.2f,0.3f,100) && rumbled, "virtual controller rumble");
    }
    SDL_DetachVirtualJoystick(id);
    frame();
    check(!nc_gamepad_connected(pad), "controller disconnect");
    NcToolWindow a = nc_open_tool_window(96,64,"Inspector");
    NcToolWindow b = nc_open_tool_window(64,96,"Palette");
    NcImage image = nc_gen_image_color(32,32,NC_LIME);
    frame();
    NcToolInput state;
    check(a.id && b.id && a.id != b.id && nc_tool_input(a,&state) && state.width == 96 &&
          nc_present_tool_window(a,image) && nc_present_tool_window(b,image), "two independent tool surfaces");
    nc_close_tool_window(a);
    check(!nc_tool_input(a,&state) && nc_tool_input(b,&state), "stale tool rejected, sibling stays open");
    nc_unload_image(image);
    frame(); // b is released with the main window
}
#endif

int main(void)
{
    check(!nc_input_recording() && !nc_action_down("jump") && !nc_open_tool_window(1,1,"bad").id,
          "safe before initialization");
    if (!nc_open_window(320,200,"Nocturne input tests"))
        return 1;
    nc_set_target_fps(0);
    check(!nc_update_gamepad_mappings(NULL) && !nc_update_gamepad_mappings("") &&
          nc_update_gamepad_mappings("03000000123400005678000000000000,Test Pad,a:b0,leftx:a0,\n"),
          "SDL-style controller mapping import");
    actions();
    gestures();
    events();
#ifdef NC_SDL3
    extended();
#endif
    nc_close_window();
    check(!nc_input_frame_count() && !nc_get_touch_count() && !nc_gamepad_count() &&
          !nc_action_down("jump") && !*nc_text_input(), "input state cleaned up");
    return failures ? 1 : 0;
}
