/*
    nocturne.h - public API of the Nocturne game library

    Nocturne is a simple, easy-to-use C library for making 2D and 3D games,
    part of the Faded Dream Project.

    API naming conventions
    ---------------------
      Types:       NcXxx       (NcVec2, NcColor, NcTexture ...)
      Functions:   nc_xxx      (nc_open_window, nc_draw_circle ...)
        - queries   nc_get_xxx  (nc_get_fps, nc_get_mouse_x ...)
        - setters   nc_set_xxx  (nc_set_target_fps, nc_set_window_title ...)
        - predicates            (nc_key_down, nc_mouse_button_pressed ...)
      Constants / enums: NC_XXX (NC_KEY_A, NC_COLOR(20,16,40,255), NC_WHITE)

    Usage
    -----
      #include "nocturne.h" and link against libnocturne.a:

        nc_open_window(800, 450, "My game");
        nc_set_target_fps(60);
        while (!nc_window_should_close())
        {
            nc_begin_drawing();
            nc_clear(NC_BLACK);
            ... draw things ...
            nc_end_drawing();
        }
        nc_close_window();

    Everything is single-threaded and must be called from the thread that
    opened the window. Query functions called before a window exists return
    zero / false values instead of crashing.

    License: TBD (the project owner has not picked one yet).
    Third-party dependencies and their licenses: see third_party/README.md.
*/

#ifndef NOCTURNE_H
#define NOCTURNE_H

#include <stdbool.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

//----------------------------------------------------------------------------------
// Version
//----------------------------------------------------------------------------------

#define NC_VERSION_MAJOR 0
#define NC_VERSION_MINOR 1
#define NC_VERSION_PATCH 0
#define NC_VERSION_STRING "0.1.0"

//----------------------------------------------------------------------------------
// Basic types: colors, vectors, matrices
//----------------------------------------------------------------------------------

// Color, 8 bits per channel, alpha 0 = fully transparent.
typedef struct NcColor { uint8_t r, g, b, a; } NcColor;

// Build a color from 0-255 channel values (clamped).
#define NC_COLOR(r, g, b, a) \
    ((NcColor){ (uint8_t)((r) < 0 ? 0 : ((r) > 255 ? 255 : (r))), \
                (uint8_t)((g) < 0 ? 0 : ((g) > 255 ? 255 : (g))), \
                (uint8_t)((b) < 0 ? 0 : ((b) > 255 ? 255 : (b))), \
                (uint8_t)((a) < 0 ? 0 : ((a) > 255 ? 255 : (a))) })

// Predefined colors.
#define NC_BLACK         NC_COLOR(  0,   0,   0, 255)
#define NC_WHITE         NC_COLOR(255, 255, 255, 255)
#define NC_RED           NC_COLOR(255,   0,   0, 255)
#define NC_GREEN         NC_COLOR(  0, 255,   0, 255)
#define NC_BLUE          NC_COLOR(  0,   0, 255, 255)
#define NC_YELLOW        NC_COLOR(255, 255,   0, 255)
#define NC_MAGENTA       NC_COLOR(255,   0, 255, 255)
#define NC_CYAN          NC_COLOR(  0, 255, 255, 255)
#define NC_ORANGE        NC_COLOR(255, 161,   0, 255)
#define NC_GRAY          NC_COLOR(130, 130, 130, 255)
#define NC_DARKGRAY      NC_COLOR( 80,  80,  80, 255)
#define NC_LIGHTGRAY     NC_COLOR(200, 200, 200, 255)
#define NC_MAROON        NC_COLOR(190,  33,  55, 255)
#define NC_DARKBLUE      NC_COLOR(  0,  82, 172, 255)
#define NC_LIME          NC_COLOR(  0, 158,  47, 255)
#define NC_DARKPURPLE    NC_COLOR(112,  31, 126, 255)
#define NC_VIOLET        NC_COLOR(135,  60, 190, 255)
#define NC_PINK          NC_COLOR(255, 109, 193, 255)
#define NC_BROWN         NC_COLOR(127, 106,  79, 255)
#define NC_BEIGE         NC_COLOR(211, 176, 131, 255)
#define NC_SKYBLUE       NC_COLOR(102, 191, 255, 255)
#define NC_RAYWHITE      NC_COLOR(245, 245, 245, 255) // soft white, reads well on colored backgrounds
#define NC_NOCTURNE      NC_COLOR( 16,  12,  38, 255) // project brand color (deep night blue)

// 2D float vector.
typedef struct NcVec2 { float x, y; } NcVec2;

// 3D float vector.
typedef struct NcVec3 { float x, y, z; } NcVec3;

// 4D float vector / RGBA float color.
typedef struct NcVec4 { float x, y, z, w; } NcVec4;

// 4x4 float matrix, column-major (OpenGL convention).
typedef struct NcMat4 { float m[16]; } NcMat4;

// Axis-aligned rectangle (x, y = top-left corner).
typedef struct NcRect { float x, y, width, height; } NcRect;

//----------------------------------------------------------------------------------
// Logging
//----------------------------------------------------------------------------------

typedef enum NcLogLevel {
    NC_LOG_ALL = 0,      // print everything
    NC_LOG_DEBUG,        // internal details, usually only useful while developing Nocturn itself
    NC_LOG_INFO,         // normal operation, successful loads
    NC_LOG_WARNING,     // something looks wrong but we can keep going
    NC_LOG_ERROR,       // an operation failed
    NC_LOG_NONE         // print nothing
} NcLogLevel;

// Set the minimum level that gets printed (default NC_LOG_INFO).
void nc_set_log_level(NcLogLevel level);

// Print a log line: nc_log(NC_LOG_WARNING, "file missing: %s", path);
void nc_log(NcLogLevel level, const char *fmt, ...);

//----------------------------------------------------------------------------------
// Window and main loop
//----------------------------------------------------------------------------------

// Open a window (width x height, client area) and its OpenGL context.
// Returns false (and logs the reason) if the window or context could not be
// created; in that case all other calls become harmless no-ops.
bool nc_open_window(int width, int height, const char *title);

// Close the window and release everything Nocturne owns.
void nc_close_window(void);

// True when the user asked to close the window (title bar X, Alt-F4, ...).
bool nc_window_should_close(void);

// Programmatically ask the main loop to stop (same as the user closing it).
void nc_set_window_should_close(bool should_close);

void nc_set_window_title(const char *title);
void nc_set_window_size(int width, int height);
void nc_set_window_position(int x, int y);
int nc_get_window_width(void);
int nc_get_window_height(void);

// Match frame presentation to the monitor refresh rate. Default is off;
// use nc_set_target_fps() instead when vsync is off.
void nc_set_vsync(bool on);

// Start a frame: polls input events. Call once at the top of the loop.
void nc_begin_drawing(void);

// Finish a frame: shows the drawn image, waits to hit the target FPS and
// updates nc_get_fps() / nc_get_frame_time(). Call once at the bottom.
void nc_end_drawing(void);

// Fill the whole drawing surface with a solid color.
void nc_clear(NcColor color);

//----------------------------------------------------------------------------------
// Timing
//----------------------------------------------------------------------------------

// Target frame rate in frames per second. 0 = unlimited. Default 60.
// Ignored while vsync is on.
void nc_set_target_fps(int fps);

// Frames per second measured over the last ~0.5 s.
int nc_get_fps(void);

// Duration of the previous frame, in seconds (e.g. 0.016 for 60 FPS).
float nc_get_frame_time(void);

// Seconds elapsed since nc_open_window().
double nc_get_time(void);

//----------------------------------------------------------------------------------
// Input: keyboard
//----------------------------------------------------------------------------------

typedef enum NcKey {
    NC_KEY_NONE = 0,
    // Letters
    NC_KEY_A, NC_KEY_B, NC_KEY_C, NC_KEY_D, NC_KEY_E,
    NC_KEY_F, NC_KEY_G, NC_KEY_H, NC_KEY_I, NC_KEY_J,
    NC_KEY_K, NC_KEY_L, NC_KEY_M, NC_KEY_N, NC_KEY_O,
    NC_KEY_P, NC_KEY_Q, NC_KEY_R, NC_KEY_S, NC_KEY_T,
    NC_KEY_U, NC_KEY_V, NC_KEY_W, NC_KEY_X, NC_KEY_Y,
    NC_KEY_Z,
    // Digits
    NC_KEY_ZERO, NC_KEY_ONE, NC_KEY_TWO, NC_KEY_THREE, NC_KEY_FOUR,
    NC_KEY_FIVE, NC_KEY_SIX, NC_KEY_SEVEN, NC_KEY_EIGHT, NC_KEY_NINE,
    // Function keys
    NC_KEY_F1, NC_KEY_F2, NC_KEY_F3, NC_KEY_F4, NC_KEY_F5, NC_KEY_F6,
    NC_KEY_F7, NC_KEY_F8, NC_KEY_F9, NC_KEY_F10, NC_KEY_F11, NC_KEY_F12,
    // Navigation and editing
    NC_KEY_SPACE, NC_KEY_ESCAPE, NC_KEY_ENTER, NC_KEY_TAB, NC_KEY_BACKSPACE,
    NC_KEY_INSERT, NC_KEY_DELETE, NC_KEY_RIGHT, NC_KEY_LEFT,
    NC_KEY_DOWN, NC_KEY_UP, NC_KEY_PAGE_UP, NC_KEY_PAGE_DOWN,
    NC_KEY_HOME, NC_KEY_END, NC_KEY_CAPS_LOCK,
    NC_KEY_SCROLL_LOCK, NC_KEY_NUM_LOCK, NC_KEY_PRINT_SCREEN, NC_KEY_PAUSE,
    // Modifiers (left and right variants are separate)
    NC_KEY_LEFT_SHIFT, NC_KEY_LEFT_CONTROL, NC_KEY_LEFT_ALT, NC_KEY_LEFT_SUPER,
    NC_KEY_RIGHT_SHIFT, NC_KEY_RIGHT_CONTROL, NC_KEY_RIGHT_ALT, NC_KEY_RIGHT_SUPER,
    NC_KEY_MENU,
    // Punctuation
    NC_KEY_APOSTROPHE, NC_KEY_COMMA, NC_KEY_MINUS, NC_KEY_PERIOD, NC_KEY_SLASH,
    NC_KEY_SEMICOLON, NC_KEY_EQUAL, NC_KEY_LEFT_BRACKET, NC_KEY_BACKSLASH,
    NC_KEY_RIGHT_BRACKET, NC_KEY_GRAVE,
    // Keypad
    NC_KEY_KP_ZERO, NC_KEY_KP_ONE, NC_KEY_KP_TWO, NC_KEY_KP_THREE,
    NC_KEY_KP_FOUR, NC_KEY_KP_FIVE, NC_KEY_KP_SIX, NC_KEY_KP_SEVEN,
    NC_KEY_KP_EIGHT, NC_KEY_KP_NINE, NC_KEY_KP_DECIMAL, NC_KEY_KP_DIVIDE,
    NC_KEY_KP_MULTIPLY, NC_KEY_KP_SUBTRACT, NC_KEY_KP_ADD, NC_KEY_KP_ENTER,
    NC_KEY_KP_EQUAL,
    NC_KEY_COUNT // internal sentinel, not a real key
} NcKey;

// Key is being held down right now.
bool nc_key_down(NcKey key);

// Key is not held down.
bool nc_key_up(NcKey key);

// Key went down during this frame (between nc_begin_drawing and nc_end_drawing).
bool nc_key_pressed(NcKey key);

// Key came back up during this frame.
bool nc_key_released(NcKey key);

//----------------------------------------------------------------------------------
// Input: mouse
//----------------------------------------------------------------------------------

typedef enum NcMouseButton {
    NC_MOUSE_BUTTON_LEFT = 0,
    NC_MOUSE_BUTTON_RIGHT,
    NC_MOUSE_BUTTON_MIDDLE,
    NC_MOUSE_BUTTON_BACK,   // "side" buttons
    NC_MOUSE_BUTTON_FORWARD,
    NC_MOUSE_BUTTON_COUNT   // internal sentinel
} NcMouseButton;

// Mouse position in window coordinates (top-left of the client area = 0,0).
float nc_get_mouse_x(void);
float nc_get_mouse_y(void);
NcVec2 nc_get_mouse_position(void);

// Move the mouse cursor (window coordinates).
void nc_set_mouse_position(float x, float y);

// Show or hide the cursor.
void nc_show_cursor(bool visible);

// Mouse wheel movement this frame; one notch = 1.0. Positive is up.
float nc_get_mouse_wheel(void);

// Horizontal wheel / trackpad swipe this frame. Positive is right.
float nc_get_mouse_wheel_x(void);

bool nc_mouse_button_down(NcMouseButton button);
bool nc_mouse_button_up(NcMouseButton button);
bool nc_mouse_button_pressed(NcMouseButton button);
bool nc_mouse_button_released(NcMouseButton button);

//----------------------------------------------------------------------------------
// Math helpers: vectors
//----------------------------------------------------------------------------------

NcVec2 nc_vec2(float x, float y);
NcVec2 nc_vec2_add(NcVec2 a, NcVec2 b);
NcVec2 nc_vec2_sub(NcVec2 a, NcVec2 b);
NcVec2 nc_vec2_scale(NcVec2 v, float s);
float nc_vec2_dot(NcVec2 a, NcVec2 b);
float nc_vec2_length(NcVec2 v);
NcVec2 nc_vec2_normalize(NcVec2 v);
NcVec2 nc_vec2_lerp(NcVec2 a, NcVec2 b, float t);

NcVec3 nc_vec3(float x, float y, float z);
NcVec3 nc_vec3_add(NcVec3 a, NcVec3 b);
NcVec3 nc_vec3_sub(NcVec3 a, NcVec3 b);
NcVec3 nc_vec3_scale(NcVec3 v, float s);
float nc_vec3_dot(NcVec3 a, NcVec3 b);
NcVec3 nc_vec3_cross(NcVec3 a, NcVec3 b);
float nc_vec3_length(NcVec3 v);
NcVec3 nc_vec3_normalize(NcVec3 v);
NcVec3 nc_vec3_lerp(NcVec3 a, NcVec3 b, float t);

NcVec4 nc_vec4(float x, float y, float z, float w);
NcVec4 nc_vec4_lerp(NcVec4 a, NcVec4 b, float t);

// A color with a different alpha (t in 0..1).
NcColor nc_fade(NcColor color, float t);

#ifdef __cplusplus
}
#endif

#endif // NOCTURNE_H
