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

    License: zlib (see LICENSE at the repo root; same license as GLFW, so
    Nocturne and its windowing layer never disagree on what you may do).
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
#define NC_VERSION_MINOR 2
#define NC_VERSION_PATCH 0
#define NC_VERSION_STRING "0.2.0"

// Mobile targets use the same main(void) loop as desktop games.
#if defined(__EMSCRIPTEN__)
#define NC_PLATFORM_WEB
#elif defined(__ANDROID__)
#define NC_PLATFORM_ANDROID
#elif defined(__APPLE__) && defined(__ENVIRONMENT_IPHONE_OS_VERSION_MIN_REQUIRED__)
#define NC_PLATFORM_IOS
#endif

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
#define NC_TRANSPARENT    NC_COLOR(  0,   0,   0,   0)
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
#define NC_SOFTWHITE     NC_COLOR(245, 245, 245, 255) // off-white, reads well on colored backgrounds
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
typedef struct NcRectF { float u0, v0, u1, v1; } NcRectF; // normalized UV rect

//----------------------------------------------------------------------------------
// Worker jobs (thread pool)
//----------------------------------------------------------------------------------

// Submit fn(user) to run on a worker thread. When done is not NULL it runs
// on the MAIN thread at the next nc_poll_jobs() - GPU work belongs there.
// Returns false when the queue is full or the system is shut down.
typedef void (*NcJobFn)(void *user);
bool nc_run_job(NcJobFn fn, void *user, NcJobFn done);
// Drain completed jobs now (call once per frame); returns callbacks run.
int nc_poll_jobs(void);
// Block until every submitted job has run and been polled.
void nc_wait_jobs(void);
// Pool size, default cores-1 (clamped to [1,16]); set before first job.
void nc_set_job_threads(int threads);
int nc_get_job_threads(void);
// Web build: jobs run inline on the main thread (no worker pool).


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
// Current log level (debug instrumentation like the GL state trail is
// emitted only at NC_LOG_DEBUG and above).
NcLogLevel nc_get_log_level(void);

// Print a log line: nc_log(NC_LOG_WARNING, "file missing: %s", path);
void nc_log(NcLogLevel level, const char *fmt, ...);

//----------------------------------------------------------------------------------
// Window and main loop
//----------------------------------------------------------------------------------

// Open a window (width x height, client area) and its OpenGL context.
// Returns false (and logs the reason) if the window or context could not be
// created; in that case all other calls become harmless no-ops.
bool nc_open_window(int width, int height, const char *title);

typedef enum NcWindowFlag {
    NC_FLAG_FIXED_SIZE = 1 << 0,
    NC_FLAG_BORDERLESS = 1 << 1,
    NC_FLAG_FULLSCREEN = 1 << 2,
    NC_FLAG_VSYNC = 1 << 3,
    NC_FLAG_MSAA_4X = 1 << 4
} NcWindowFlag;

bool nc_open_window_ex(int width, int height, const char *title, unsigned int flags);

typedef struct NcMonitorInfo {
    int width, height;   // current video mode in pixels
    int refresh_rate;    // Hz, zero if unknown
    NcVec2 scale;        // content scale for UI sizing
} NcMonitorInfo;

int nc_get_monitor_count(void);
NcMonitorInfo nc_get_monitor_info(int index); // primary is 0, invalid returns zeroed info
bool nc_is_window_fullscreen(void);
bool nc_set_window_fullscreen(bool enabled, int monitor);
void nc_set_window_resizable(bool enabled);
void nc_set_window_borderless(bool enabled);
int nc_get_framebuffer_width(void);
int nc_get_framebuffer_height(void);
NcVec2 nc_get_window_scale(void);
// Center a virtual canvas in the window. Integer scaling still shrinks to fit.
NcRect nc_get_letterbox_rect(int width, int height, bool integer_scale);
// Coordinates in the bars map outside the canvas.
NcVec2 nc_window_to_virtual(NcVec2 point, int width, int height, bool integer_scale);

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
// Enable adaptive vsync when available, otherwise use normal vsync and return false.
bool nc_set_adaptive_vsync(void);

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

// Touch contacts are in logical window coordinates. An ID is stable for
// the lifetime of a contact, while its index can change after a release.
#define NC_MAX_TOUCHES 16
typedef struct NcTouch {
    int64_t id;
    NcVec2 position;
} NcTouch;

int nc_get_touch_count(void);
bool nc_get_touch(int index, NcTouch *out);

// On mobile this callback runs on the game thread before suspension and
// after resuming. Use it to pause or restore game-specific state.
typedef void (*NcLifecycleCallback)(bool paused, void *user);
void nc_set_lifecycle_callback(NcLifecycleCallback callback, void *user);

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

// Scalar helpers.
float nc_clamp(float value, float low, float high); // keep value inside [low, high]
float nc_lerp(float a, float b, float t);           // a + (b - a) * t

//----------------------------------------------------------------------------------
// Easing, timers and sequences (seconds, advanced explicitly by the caller)
//----------------------------------------------------------------------------------

typedef enum NcEase {
    NC_EASE_LINEAR, NC_EASE_QUAD_IN, NC_EASE_QUAD_OUT, NC_EASE_QUAD_IN_OUT,
    NC_EASE_CUBIC_IN, NC_EASE_CUBIC_OUT, NC_EASE_CUBIC_IN_OUT,
    NC_EASE_SINE_IN_OUT, NC_EASE_SMOOTHSTEP, NC_EASE_BACK_OUT, NC_EASE_BOUNCE_OUT
} NcEase;

float nc_ease(NcEase curve, float progress);

typedef struct NcTimer {
    double duration, elapsed;
    bool repeat, paused, finished;
} NcTimer;

NcTimer nc_make_timer(double seconds, bool repeat);
// Returns elapsed intervals, including multiple ticks on a slow frame.
int nc_update_timer(NcTimer *timer, double dt);
void nc_restart_timer(NcTimer *timer);

typedef struct NcTween {
    NcTimer timer;
    float start, end, value;
    NcEase curve;
} NcTween;

NcTween nc_make_tween(float start, float end, double seconds, NcEase curve);
float nc_update_tween(NcTween *tween, double dt);

// A NULL value waits. The optional callback runs once on step completion.
typedef struct NcSequenceStep {
    double duration;
    float *value;
    float start, end;
    NcEase curve;
    void (*on_complete)(void *user);
} NcSequenceStep;

typedef struct NcSequence {
    const NcSequenceStep *steps; // borrowed
    int count, index;
    double elapsed;
    void *user;
    bool paused, finished;
} NcSequence;

NcSequence nc_make_sequence(const NcSequenceStep *steps, int count, void *user);
void nc_restart_sequence(NcSequence *sequence);
bool nc_update_sequence(NcSequence *sequence, double dt);

//----------------------------------------------------------------------------------
// Math helpers: matrices (column-major, like OpenGL)
//----------------------------------------------------------------------------------

NcMat4 nc_mat4_identity(void);
NcMat4 nc_mat4_multiply(NcMat4 a, NcMat4 b);       // a * b, applied to a column vector
NcMat4 nc_mat4_translate(float x, float y, float z);
NcMat4 nc_mat4_scale(float x, float y, float z);
NcMat4 nc_mat4_rotate_x(float degrees);
NcMat4 nc_mat4_rotate_y(float degrees);
NcMat4 nc_mat4_rotate_z(float degrees);
NcMat4 nc_mat4_ortho(float left, float right, float bottom, float top, float near_z, float far_z);
NcMat4 nc_mat4_perspective(float fov_y_degrees, float aspect, float near_z, float far_z);
NcMat4 nc_mat4_look_at(NcVec3 eye, NcVec3 target, NcVec3 up);
NcVec3 nc_vec3_transform(NcMat4 m, NcVec3 v);       // apply matrix to point (w = 1)

//----------------------------------------------------------------------------------
// Images (CPU-side pixel data)
//----------------------------------------------------------------------------------

typedef struct NcImage {
    int width;
    int height;
    int channels;    // always 4 (RGBA) after loading
    NcColor *pixels; // width * height, top row first; NULL if invalid
} NcImage;

// Set the desktop window icon from RGBA pixels. An empty image restores the default.
void nc_set_window_icon(NcImage image);

// Load PNG/BMP/JPG/TGA... from a file. Invalid path or format gives
// width == 0 / pixels == NULL and logs the reason.
NcImage nc_load_image(const char *path);
NcImage nc_load_image_from_memory(const unsigned char *data, int bytes);

// New solid-color image (good for building procedural assets pixel by pixel).
NcImage nc_gen_image_color(int width, int height, NcColor color);

// Independent copy (call before modifying pixels of a shared image).
NcImage nc_image_copy(NcImage image);

// CPU-side pixel painting (does not touch any GPU texture).
void nc_image_draw_pixel(NcImage *image, int x, int y, NcColor color);

// Grab the current drawing surface as an image (top row first).
NcImage nc_load_image_from_screen(void);
// Read one pixel of the current frame (window or bound render target).
// Cheaper than a full-screen nc_load_image_from_screen() for probes.
NcColor nc_read_screen_pixel(int x, int y);
// Snapshot of the GL state the shadow path touches, for diagnostics
// (example 35 prints it after every shadow-pass stage on real GPUs):
// framebuffer binding, draw buffer, viewport, depth mask, glGetError.
// Fills the struct through the GL driver and returns false when the
// queries are unavailable (non-GL backends). The values are read AFTER
// the call you are diagnosing, in the context that call left behind.
typedef struct NcGLState {
    unsigned int framebuffer; // GL_FRAMEBUFFER_BINDING
    unsigned int draw_buffer; // GL_DRAW_BUFFER (0x405 = GL_BACK etc.)
    int viewport_w, viewport_h;
    int depth_mask;           // 1 = depth writes on
    unsigned int gl_error;    // glGetError() at query time (0 = clean)
} NcGLState;
bool nc_debug_gl_state(NcGLState *out);


// Free an image (safe to call twice).
void nc_unload_image(NcImage image);

// Save the current drawing surface to a PNG file.
void nc_take_screenshot(const char *path);

//----------------------------------------------------------------------------------
// Textures (GPU-side images)
//----------------------------------------------------------------------------------

typedef struct NcTexture {
    unsigned int id; // renderer handle, zero if invalid
    int width;
    int height;
    int mipmaps;    // number of mip levels (1 = no mipmapping yet)
    int format;     // NcPixelFormat
    unsigned int token; // resource-table handle (index + generation)
} NcTexture;

typedef enum NcPixelFormat {
    NC_PIXELFORMAT_RGBA8 = 0, // 8 bits per channel, RGBA
    NC_PIXELFORMAT_BC1_RGB,
    NC_PIXELFORMAT_BC3_RGBA,
    NC_PIXELFORMAT_ETC2_RGB,
    NC_PIXELFORMAT_ETC2_RGBA,
    NC_PIXELFORMAT_ASTC_4X4_RGBA
} NcPixelFormat;

typedef enum NcTextureFilter {
    NC_FILTER_POINT = 0, // crisp pixels; good for pixel art
    NC_FILTER_LINEAR,    // smooth scaling; good for photos and text
    NC_FILTER_TRILINEAR  // linear between mip levels; falls back to linear without mipmaps
} NcTextureFilter;

typedef enum NcTextureWrap {
    NC_WRAP_CLAMP = 0,   // extend the edge pixels (default)
    NC_WRAP_REPEAT,      // tile the texture
    NC_WRAP_MIRROR       // reverse every other tile
} NcTextureWrap;

// Load a file directly as a texture.
NcTexture nc_load_texture(const char *path);

// Upload an image as a texture.
NcTexture nc_load_texture_from_image(NcImage image);

// Upload a single packed mip level from 4x4 blocks, without a file header.
bool nc_is_texture_format_supported(NcPixelFormat format);
NcTexture nc_load_compressed_texture(const void *data, int bytes, int width, int height,
                                     NcPixelFormat format);

typedef struct NcCubemap {
    unsigned int id;
    int size;
} NcCubemap;

// Six equally sized square RGBA images in +X, -X, +Y, -Y, +Z, -Z order.
NcCubemap nc_load_cubemap(const NcImage faces[6]);
void nc_unload_cubemap(NcCubemap cubemap);

void nc_unload_texture(NcTexture texture);
void nc_set_texture_filter(NcTexture texture, NcTextureFilter filter);
void nc_set_texture_wrap(NcTexture texture, NcTextureWrap wrap);
// Regenerate from level zero and update texture->mipmaps. Filtering stays unchanged.
bool nc_generate_texture_mipmaps(NcTexture *texture);
// Returns the actual level (1 disables anisotropy), or 0 for an invalid texture.
int nc_set_texture_anisotropy(NcTexture texture, int level);

//----------------------------------------------------------------------------------
// 2D drawing: blending and clipping
//----------------------------------------------------------------------------------

typedef enum NcBlendMode {
    NC_BLEND_ALPHA = 0,    // default: source over, honors transparency
    NC_BLEND_ADD,          // glowing effects
    NC_BLEND_MULTIPLY,     // tinting / shadowing what is below
    NC_BLEND_NONE,         // no blending; opaque copy
    NC_BLEND_PREMULTIPLIED, // source RGB already multiplied by alpha
    NC_BLEND_SUBTRACT      // destination minus source times source alpha
} NcBlendMode;

typedef enum NcBlendFactor {
    NC_FACTOR_ZERO, NC_FACTOR_ONE,
    NC_FACTOR_SRC_COLOR, NC_FACTOR_ONE_MINUS_SRC_COLOR,
    NC_FACTOR_SRC_ALPHA, NC_FACTOR_ONE_MINUS_SRC_ALPHA,
    NC_FACTOR_DST_COLOR, NC_FACTOR_ONE_MINUS_DST_COLOR,
    NC_FACTOR_DST_ALPHA, NC_FACTOR_ONE_MINUS_DST_ALPHA
} NcBlendFactor;

typedef enum NcBlendEquation {
    NC_EQUATION_ADD,
    NC_EQUATION_SUBTRACT,         // source minus destination
    NC_EQUATION_REVERSE_SUBTRACT  // destination minus source
} NcBlendEquation;

void nc_set_blend_mode(NcBlendMode mode);
void nc_set_blend_custom(NcBlendFactor source, NcBlendFactor destination, NcBlendEquation equation);

// Window stencil masks work across 2D and 3D draws. WRITE also draws color.
// Clear explicitly before starting a mask. Offscreen targets have no stencil.
typedef enum NcStencilMode {
    NC_STENCIL_OFF = 0, NC_STENCIL_WRITE, NC_STENCIL_EQUAL, NC_STENCIL_NOT_EQUAL
} NcStencilMode;

bool nc_clear_stencil(void);
bool nc_set_stencil_mode(NcStencilMode mode, unsigned char reference);

// Restrict drawing to a rectangle (window coordinates); ends automatically
// at nc_end_drawing().
void nc_begin_scissor(int x, int y, int width, int height);
void nc_end_scissor(void);

//----------------------------------------------------------------------------------
// 2D drawing: shapes
//----------------------------------------------------------------------------------

void nc_draw_pixel(int x, int y, NcColor color);
void nc_draw_line(float x1, float y1, float x2, float y2, float thickness, NcColor color);
void nc_draw_rectangle(float x, float y, float width, float height, NcColor color);
void nc_draw_rectangle_lines(float x, float y, float width, float height, float thickness, NcColor color);
void nc_draw_circle(float center_x, float center_y, float radius, NcColor color);
void nc_draw_circle_lines(float center_x, float center_y, float radius, float thickness, NcColor color);
void nc_draw_ellipse(float center_x, float center_y, float radius_x, float radius_y, NcColor color);
void nc_draw_ring(float center_x, float center_y, float inner_radius, float outer_radius,
                 float start_angle_deg, float end_angle_deg, int segments, NcColor color);
void nc_draw_triangle(NcVec2 a, NcVec2 b, NcVec2 c, NcColor color);
void nc_draw_triangle_lines(NcVec2 a, NcVec2 b, NcVec2 c, float thickness, NcColor color);
void nc_draw_polygon(float center_x, float center_y, int sides, float radius,
                     float rotation_deg, NcColor color);

//----------------------------------------------------------------------------------
// 2D drawing: textures
//----------------------------------------------------------------------------------

// Full texture at (x, y), multiplied by tint (use NC_WHITE for no tint).
void nc_draw_texture(NcTexture texture, float x, float y, NcColor tint);

// Sub-rectangle of a texture (source is in texture pixels).
void nc_draw_texture_rec(NcTexture texture, NcRect source, float x, float y, NcColor tint);

// Full control: source sub-rect, destination rect, pivot (in dest pixels,
// relative to dest top-left), rotation in degrees clockwise, tint.
// Negative dest width/height flips the image.
void nc_draw_texture_pro(NcTexture texture, NcRect source, NcRect dest,
                         NcVec2 pivot, float rotation_deg, NcColor tint);

//----------------------------------------------------------------------------------
// 2D drawing: sprites
//----------------------------------------------------------------------------------

// A sprite is a texture, the part of it to draw, and a pivot to rotate around.
typedef struct NcSprite {
    NcTexture texture;
    NcRect source;    // which part of the texture; full texture if zeroed
    NcVec2 pivot;     // rotation/placement anchor, in source pixels
} NcSprite;

// Sprite from an existing texture: sub-rect (zero = whole texture),
// pivot in pixels from the source top-left corner.
NcSprite nc_make_sprite(NcTexture texture, NcRect source, NcVec2 pivot);

// Load an image file as a sprite; pivot = texture center.
NcSprite nc_load_sprite(const char *path);

// Draw a sprite with its pivot at (x, y), rotated and scaled.
// For independent horizontal and vertical mirroring use nc_draw_sprite_ex.
void nc_draw_sprite(NcSprite sprite, float x, float y,
                    float rotation_deg, float scale, NcColor tint);
// Negative scale components mirror around the sprite pivot.
void nc_draw_sprite_ex(NcSprite sprite, NcVec2 position, NcVec2 scale, float rotation, NcColor tint);

typedef struct NcAtlasFrame {
    const char *name;
    NcRect source;
    NcVec2 pivot;
    float duration; // seconds, zero selects the animation default
    int event;      // zero means no event
} NcAtlasFrame;

typedef struct NcAtlas {
    NcTexture texture;
    const NcAtlasFrame *frames; // borrowed, NULL for a regular grid
    int count, columns, tile_width, tile_height;
} NcAtlas;

NcAtlas nc_make_atlas(NcTexture texture, const NcAtlasFrame *frames, int count);
NcAtlas nc_make_sprite_sheet(NcTexture texture, int frame_width, int frame_height);
int nc_find_atlas_frame(NcAtlas atlas, const char *name);
NcSprite nc_get_atlas_sprite(NcAtlas atlas, int index);

typedef enum NcPlayback {
    NC_PLAY_ONCE, NC_PLAY_LOOP, NC_PLAY_PING_PONG
} NcPlayback;

typedef void (*NcFrameEvent)(int frame, int event, void *user);

typedef struct NcAnimation {
    NcAtlas atlas;
    int first, count, frame, direction;
    float elapsed, frame_duration;
    NcPlayback mode;
    bool paused, finished;
    NcFrameEvent on_frame;
    void *user;
} NcAnimation;

NcAnimation nc_make_animation(NcAtlas atlas, int first, int count, float fps, NcPlayback mode);
void nc_restart_animation(NcAnimation *animation);
void nc_update_animation(NcAnimation *animation, float dt);
NcSprite nc_get_animation_sprite(NcAnimation animation);

// Particles use caller-owned storage. The same simulation drives XY sprites
// (pixels) and camera-facing 3D billboards (world units).
typedef struct NcParticle {
    NcVec3 position, velocity;
    float age, lifetime;
} NcParticle;

typedef struct NcParticleSettings {
    NcVec3 velocity, spread; // initial velocity +/- spread on each axis
    NcVec3 acceleration;
    float rate, lifetime;    // particles per second, seconds
    float start_size, end_size; // side length over the particle's life
    NcColor tint;
} NcParticleSettings;

typedef struct NcParticleEmitter {
    NcParticle *particles;
    int count, capacity;
    NcParticleSettings settings;
    NcVec3 position;
    uint32_t seed;
    double remainder;
} NcParticleEmitter;

// Text presets contain settings only. Failed loads leave *out unchanged.
bool nc_load_particle_settings(const char *path, NcParticleSettings *out);
bool nc_save_particle_settings(const char *path, NcParticleSettings settings);

NcParticleEmitter nc_make_particle_emitter(NcParticle *storage, int capacity,
                                            NcParticleSettings settings, uint32_t seed);
// Burst returns the number emitted. Excess births are discarded when full.
int nc_emit_particles(NcParticleEmitter *emitter, int count);
void nc_update_particles(NcParticleEmitter *emitter, float dt);
void nc_draw_particles_2d(const NcParticleEmitter *emitter, NcTexture texture);
void nc_draw_particles_3d(const NcParticleEmitter *emitter, NcTexture texture);

typedef struct NcNinePatch {
    NcRect source;
    float left, top, right, bottom;
} NcNinePatch;

// Repeat a source rectangle at tile_size, cropping the last row and column.
// Zero source selects the whole texture. Limit of 1,048,576 tiles per call.
void nc_draw_texture_tiled(NcTexture texture, NcRect source, NcRect dest,
                           NcVec2 tile_size, NcColor tint);
void nc_draw_nine_patch(NcTexture texture, NcNinePatch patch, NcRect dest, NcColor tint);
void nc_draw_rounded_rectangle(NcRect rect, float radius, NcColor color);
void nc_draw_rectangle_gradient(NcRect rect, NcColor top_left, NcColor top_right,
                                NcColor bottom_right, NcColor bottom_left);
void nc_draw_bezier(NcVec2 start, NcVec2 control1, NcVec2 control2, NcVec2 end,
                    float thickness, NcColor color);
void nc_draw_spline(const NcVec2 *points, int count, float thickness, NcColor color);
// Convex perimeter with normalized texture coordinates.
void nc_draw_textured_polygon(NcTexture texture, const NcVec2 *points, const NcVec2 *uv,
                              int count, NcColor tint);

//----------------------------------------------------------------------------------
// Fonts and text
//----------------------------------------------------------------------------------

typedef struct NcGlyph {
    int codepoint;   // Unicode value of this glyph
    NcRect rect;     // position/size in the atlas texture, pixels
    int xadvance;    // how far the cursor moves after this glyph, pixels
    int xoffset;     // glyph left edge relative to the cursor, pixels
    int yoffset;     // glyph top edge relative to the text line top, pixels
} NcGlyph;

typedef enum NcFontMode { NC_FONT_BITMAP, NC_FONT_SDF, NC_FONT_MSDF } NcFontMode;

typedef struct NcFont {
    NcTexture texture; // atlas holding all glyphs
    int base_size;      // pixel size the glyphs were baked at
    NcGlyph *glyphs;    // sorted by codepoint
    int glyph_count;
    NcFontMode mode;
    float distance_range;
} NcFont;

// Load a TTF/OTF font file baked at the given pixel size, ASCII 32..126.
// Invalid path gives base_size == 0.
NcFont nc_load_font(const char *path, int size);

// Same, with an explicit list of codepoints (allows non-ASCII sets).
NcFont nc_load_font_ex(const char *path, int size, const int *codepoints, int count);

// The built-in font (16 px, ASCII). Loaded once, shared; do not unload it.
NcFont nc_load_font_default(void);

void nc_unload_font(NcFont font);

// Text with the default font at its native size (16 px). printf-style:
// nc_draw_text(10, 10, NC_WHITE, "score: %d", score);
#if defined(__GNUC__)
void nc_draw_text(int x, int y, NcColor color, const char *fmt, ...) __attribute__((format(printf, 4, 5)));
void nc_draw_text_ex(NcFont font, int x, int y, float size, float spacing,
                     NcColor color, const char *fmt, ...) __attribute__((format(printf, 7, 8)));
#else
void nc_draw_text(int x, int y, NcColor color, const char *fmt, ...);
void nc_draw_text_ex(NcFont font, int x, int y, float size, float spacing,
                     NcColor color, const char *fmt, ...);
#endif

// Width in pixels the text would occupy with the default font at `size`.
int nc_measure_text(const char *text, float size);

// Size (width, height) a text would occupy with a given font.
NcVec2 nc_measure_text_ex(NcFont font, const char *text, float size, float spacing);

//----------------------------------------------------------------------------------
// 2D camera
//----------------------------------------------------------------------------------

typedef struct NcCamera2D {
    NcVec2 target;   // the world point that appears at the offset
    NcVec2 offset;   // where on the screen the target appears (e.g. the center)
    float rotation;  // degrees, clockwise
    float zoom;      // 1 = normal, 2 = world drawn twice as large
} NcCamera2D;

// All 2D drawing between these two calls is transformed through the camera.
// The camera transform also changes what nc_draw_* coordinates mean; shapes
// drawn with begin/end mode2d use world coordinates.
void nc_begin_mode2d(NcCamera2D camera);
void nc_end_mode2d(void);

// Convert a screen point (e.g. the mouse position) into world coordinates
// for a camera, outside of a mode2d block.
NcVec2 nc_screen_to_world2d(NcCamera2D camera, NcVec2 screen);
NcVec2 nc_world_to_screen2d(NcCamera2D camera, NcVec2 world);

// Half-life is the time to close half the remaining distance (zero snaps).
void nc_camera2d_follow(NcCamera2D *camera, NcVec2 target, float half_life, float dt);
// Keep the visible viewport inside world_bounds, centering oversized views.
void nc_camera2d_constrain(NcCamera2D *camera, NcRect world_bounds, NcVec2 viewport_size);

typedef struct NcCameraShake {
    float amplitude, duration, remaining;
    uint32_t seed;
} NcCameraShake;

NcCameraShake nc_make_camera_shake(float pixels, float seconds, uint32_t seed);
// Returns a temporary offset. Apply to a copy of the camera each frame.
NcVec2 nc_update_camera_shake(NcCameraShake *shake, float dt);

// Offset and picking coordinates are local to the clipped view. Do not nest.
void nc_begin_view2d(NcCamera2D camera, int x, int y, int width, int height);
void nc_end_view2d(void);

//----------------------------------------------------------------------------------
// Shaders
//----------------------------------------------------------------------------------

// A custom shader handle; 0 (zeroed struct) = invalid. Copyable by value.
typedef struct NcShader { unsigned int id; } NcShader;

// Shader mode contract: a custom shader replaces the built-in 2D program
// and sees the same vertex data. Vertex layout: attributes aPos (vec2),
// aColor (vec4), aUV (vec2); uniforms uMvp (mat4), uTexture (sampler2D).
// GLSL 120 style (attribute/varying), like the built-in shaders. A
// minimal fragment shader:
//
//     varying vec4 vColor; varying vec2 vUV;
//     uniform sampler2D uTexture;
//     uniform vec4 uTint;              // your own uniforms work too
//     void main() { gl_FragColor = texture2D(uTexture, vUV) * vColor * uTint; }

// Load a vertex+fragment shader pair from GLSL source files.
// Compilation errors are logged and give { id == 0 }.
NcShader nc_load_shader(const char *vs_path, const char *fs_path);

// Same, from NUL-terminated source strings.
NcShader nc_load_shader_from_string(const char *vs_src, const char *fs_src);
// Source bytes for GL, Metal and D3D11. Vulkan accepts binary SPIR-V.
// Native backends allow NULL with length zero to reuse a built-in stage.
NcShader nc_load_shader_from_memory(const void *vs, int vs_bytes, const void *fs, int fs_bytes);

// Release the shader (safe to call twice; a shader mode still using it is
// closed first).
void nc_unload_shader(NcShader shader);

// Uniform location by name; -1 when the uniform is absent. Look locations
// up once after loading, not per frame.
int nc_get_shader_location(NcShader shader, const char *uniform_name);

// Upload to a uniform. count is the number of components (1..4); a mat4
// goes through the matrix variant. Uniforms keep their value on the
// program; no shader mode needs to be active.
void nc_set_shader_value(NcShader shader, int location, const float *values, int count);
void nc_set_shader_value_int(NcShader shader, int location, const int *values, int count);
void nc_set_shader_value_matrix(NcShader shader, int location, NcMat4 matrix);

// Everything drawn between these two calls is rendered with `shader`
// instead of the built-in program (all 2D drawing: shapes, textures,
// sprites, text). Scissor, cameras and texture modes still apply.
// Uniform values are applied per batch flush: shapes drawn inside one
// shader mode share the uniform values at flush time; end the mode and
// begin it again to change uniforms mid-frame.
// In debug builds (NDEBUG undefined) shaders loaded from files are
// automatically recompiled when the sources change on disk; a broken
// edit keeps the last working program running and logs the error.
// Bind a samplerCube on texture unit 1. Unit 0 stays reserved for 2D textures.
bool nc_set_shader_cubemap(NcShader shader, int location, NcCubemap cubemap);
void nc_begin_shader_mode(NcShader shader);
void nc_end_shader_mode(void);

typedef enum NcPostEffect {
    NC_POST_VIGNETTE, NC_POST_CRT, NC_POST_BLOOM, NC_POST_FXAA
} NcPostEffect;

// Load once, release with nc_unload_shader. FXAA needs linear filtering.
NcShader nc_load_post_effect(NcPostEffect effect);
// Replace the current target with a filtered source, outside shader and 3D modes.
// The shader can use uTexelSize (1/width, 1/height of the source).
bool nc_draw_fullscreen_pass(NcTexture source, NcShader shader);

// Re-read the files nc_load_shader() was given and rebuild the program.
// The handle stays valid on success. Returns false when the shader was
// loaded from strings or the new sources do not compile.
bool nc_reload_shader(NcShader shader);

//----------------------------------------------------------------------------------
// Render textures (offscreen targets)
//----------------------------------------------------------------------------------

// An offscreen drawing target with a color texture and a sampleable depth
// texture. Draw into it between nc_begin_texture_mode / nc_end_texture_mode,
// then draw `texture` like any other texture.
typedef struct NcRenderTexture {
    unsigned int id;      // framebuffer object; 0 = invalid
    NcTexture texture;    // color target
    NcTexture depth;      // depth target (sampleable by shaders)
    int width;            // size in pixels
    int height;
    int samples;          // 1 for a regular target
    unsigned int msaa_fbo;
    unsigned int msaa_buffers[2]; // multisample color and depth storage
} NcRenderTexture;

// New render target. Drawing inside it uses 0..width/height coordinates;
// everything 2D and 3D works. Filtering defaults to NC_FILTER_POINT.
NcRenderTexture nc_load_render_texture(int width, int height);
// Resolve color and depth automatically on readback and at the end of texture mode.
// Requests above the device limit are clamped. Falls back to one sample if unavailable.
NcRenderTexture nc_load_render_texture_msaa(int width, int height, int samples);

// Release target and its textures (safe to call twice).
void nc_unload_render_texture(NcRenderTexture target);

// Redirect all drawing into `target` until nc_end_texture_mode().
// Restores the window viewport and projection afterwards. Nesting is not
// allowed; a mode accidentally left open at nc_end_drawing() is closed
// with a warning.
void nc_begin_texture_mode(NcRenderTexture target);
void nc_end_texture_mode(void);

//----------------------------------------------------------------------------------
// Render statistics
//----------------------------------------------------------------------------------

// What the GPU actually saw since the last nc_begin_drawing(): useful for
// performance work. Read it after nc_end_drawing() for a whole frame.
typedef struct NcRenderStats {
    int draw_calls;    // GPU draw calls (batch flushes + 3D mesh draws)
    int triangles;     // triangles submitted
    int vertices;      // vertices submitted
    int state_changes; // batch state changes that forced a flush
} NcRenderStats;

NcRenderStats nc_get_render_stats(void);

//----------------------------------------------------------------------------------
// Audio
//----------------------------------------------------------------------------------

// Sounds are fully decoded into memory and can be played many times at once
// (overlapping copies get free voices from a small pool). Music is streamed
// from disk in its own thread and should be used for longer tracks.

// A sound effect handle; copyable, null when invalid.
typedef struct NcSound { struct NcSoundData *data; } NcSound;

// A music stream handle; copyable, null when invalid.
typedef struct NcMusic { struct NcMusicData *data; } NcMusic;

// Open the audio device. Called automatically (lazily) by the load
// functions; call it yourself if you want the device ready before the
// first load, or to know early that audio is unavailable.
void nc_init_audio(void);

// Device names are copied; returns total available, even if capacity is zero.
typedef struct NcAudioDevice { char name[256]; bool is_default; } NcAudioDevice;
typedef struct NcAudioConfig {
    const char *playback; // NULL = system default
    unsigned sample_rate, period_frames; // zero = backend default
} NcAudioConfig;
int nc_audio_devices(bool capture, NcAudioDevice *out, int capacity);
bool nc_init_audio_ex(NcAudioConfig config); // only while closed
unsigned nc_audio_sample_rate(void);
// Poll occasionally on the control thread. Reports topology changes, stops
// and reroutes; close/reopen to select a replacement device if necessary.
bool nc_audio_devices_changed(void);

// Close the audio device and unload every sound/music still registered.
void nc_close_audio(void);

// True when the audio engine is running. On machines without an audio
// device the engine falls back to a silent backend: this still returns
// true, but nothing is audible.
bool nc_is_audio_ready(void);

// Supported file formats: WAV, MP3, FLAC, OGG (as provided by miniaudio and
// stb_vorbis), plus .opus (libopusfile), .xm and .mod (libopenmpt).

// Load a sound effect from a file.
NcSound nc_load_sound(const char *path);

// Build a sound effect from raw PCM samples (interleaved, signed 16-bit).
// Useful for procedurally generated sounds; the data is copied.
NcSound nc_load_sound_from_pcm(const int16_t *samples, int frame_count,
                               int channels, int sample_rate);

void nc_unload_sound(NcSound sound);
void nc_play_sound(NcSound sound);      // overlapping plays are allowed
void nc_stop_sound(NcSound sound);      // stops every playing copy
void nc_set_sound_volume(NcSound sound, float volume); // 0..1
void nc_set_sound_pitch(NcSound sound, float pitch);   // 1 = normal
void nc_set_sound_pan(NcSound sound, float pan);       // -1..1

// Each sound has 1..8 voices (default 8). Higher priorities win; ties
// replace the oldest. Changing the limit stops that sound's current voices.
bool nc_set_sound_voice_limit(NcSound sound, int limit);
bool nc_play_sound_priority(NcSound sound, int priority);
typedef struct NcAudioSource {
    NcVec3 position, velocity; // metres and metres/sec
    float min_distance, max_distance, rolloff, doppler;
} NcAudioSource;
// NULL restores ordinary stereo playback. Applies to every copy.
bool nc_set_sound_3d(NcSound sound, const NcAudioSource *source);

// Standard formats stream from disk. Optional formats and custom loops
// decode to memory. Loop interval [begin,end) in seconds, after the intro.
NcMusic nc_load_music_loop(const char *path, double begin, double end);
bool nc_crossfade_music(NcMusic from, NcMusic to, float seconds);
NcMusic nc_load_music(const char *path);
void nc_unload_music(NcMusic music);
void nc_play_music(NcMusic music);
void nc_stop_music(NcMusic music);     // stops and rewinds
void nc_pause_music(NcMusic music);
void nc_resume_music(NcMusic music);
void nc_set_music_looping(NcMusic music, bool looping);
void nc_set_music_volume(NcMusic music, float volume);
void nc_set_music_pitch(NcMusic music, float pitch);
void nc_set_music_pan(NcMusic music, float pan);
bool nc_music_is_playing(NcMusic music);

// Playback position and total length, in seconds.
float nc_get_music_time_played(NcMusic music);
float nc_get_music_time_length(NcMusic music);
void nc_seek_music(NcMusic music, float seconds);

// Mixer buses group voices so one volume, mute or effect applies to a whole
// category. Sounds start on NC_BUS_SFX and music streams on NC_BUS_MUSIC;
// route a loaded handle to another bus to move it. Every bus feeds the
// stereo output directly.
typedef enum NcBus {
    NC_BUS_SFX = 0,   // sound effects
    NC_BUS_MUSIC,     // music streams
    NC_BUS_VOICE,     // dialogue and voice lines
    NC_BUS_COUNT
} NcBus;

// Optional effect run on the audio thread after a bus is mixed and before
// its volume and mute. `stereo` holds `frames * 2` interleaved floats in
// -1..1 and may be modified in place. It must not allocate, block or call
// Nocturne. `user` is the pointer from NcBusSettings.
typedef void (*NcAudioProcessor)(float *stereo, unsigned frames, unsigned rate, void *user);

// Pull stream: fill interleaved stereo floats at the engine rate. Same
// real-time restrictions as NcAudioProcessor. Closing waits for callbacks.
typedef struct NcAudioStream { struct NcStreamData *data; } NcAudioStream;
NcAudioStream nc_open_audio_stream(NcBus bus, NcAudioProcessor generate, void *user);
void nc_close_audio_stream(NcAudioStream stream);
// One microphone at a time. Input is mono float PCM on the capture thread.
typedef void (*NcAudioCapture)(const float *mono, unsigned frames, unsigned rate, void *user);
bool nc_start_recording(const char *device, unsigned rate, NcAudioCapture capture, void *user);
void nc_stop_recording(void);

// Built-in filter on a bus, applied after mixing and before the user
// processor. Low-pass keeps frequencies below cutoff, high-pass keeps
// frequencies above it; both are second-order (12 dB/octave). `q` shapes
// resonance near cutoff (0.707 is flat/Butterworth).
typedef enum NcBusFilter {
    NC_BUS_FILTER_NONE = 0, // no filter; cutoff and q are ignored
    NC_BUS_FILTER_LOWPASS,  // cut above cutoff
    NC_BUS_FILTER_HIGHPASS  // cut below cutoff
} NcBusFilter;

typedef struct NcBusSettings {
    float volume;            // 0..4, default 1
    bool mute;               // silences the bus after filter and processor
    NcAudioProcessor processor; // NULL for no effect
    void *user;              // passed to processor
    NcBusFilter filter;      // built-in filter before processor; default NONE
    float cutoff;            // Hz in 20..20000 when filter != NONE
    float q;                 // 0.1..10 when filter != NONE; 0.707 Butterworth
    float distortion;        // 0..1 drive
    float pitch_semitones;   // -12..12, independent of tempo
    float delay_seconds;     // 0..1 (zero disables)
    float delay_mix;         // 0..1
    float delay_feedback;    // 0..0.95
    float reverb;            // 0..1 wet mix
} NcBusSettings;

// Set a bus. The settings are copied, so the struct may go out of scope, but
// the processor and user pointer must stay valid for as long as audio runs:
// replacing a processor does not wait for a call already in progress, so keep
// old user data alive until after nc_close_audio(). Filters can be changed
// live and preserve their state when only cutoff or q changes; cutoff is
// clamped below the engine's Nyquist limit. Returns false before audio is
// initialized, for an invalid bus or filter, or when volume is outside 0..4,
// an enabled filter's cutoff is outside 20..20000 Hz, q is outside 0.1..10,
// or any of those values is not finite.
bool nc_set_bus(NcBus bus, NcBusSettings settings);

// Peak absolute output on the bus since the previous call (0 before init or
// for an invalid bus). Measured after volume and mute; reading resets it.
float nc_bus_peak(NcBus bus);

// Move a sound or music stream to another bus. Returns false for invalid
// handles or buses, or before audio is initialized.
bool nc_route_sound(NcSound sound, NcBus bus);
bool nc_route_music(NcMusic music, NcBus bus);

//----------------------------------------------------------------------------------
// Input: gamepads
//----------------------------------------------------------------------------------

// Up to 16 gamepads, indexes 0..15. GLFW maps common pads to this layout
// automatically; unmapped controllers still report axes/buttons through
// their native layout when possible.

typedef enum NcGamepadButton {
    NC_PAD_BUTTON_A = 0,      // bottom face button
    NC_PAD_BUTTON_B,         // right face button
    NC_PAD_BUTTON_X,         // left face button
    NC_PAD_BUTTON_Y,         // top face button
    NC_PAD_BUTTON_LEFT_SHOULDER,
    NC_PAD_BUTTON_RIGHT_SHOULDER,
    NC_PAD_BUTTON_BACK,      // select
    NC_PAD_BUTTON_START,     // menu
    NC_PAD_BUTTON_GUIDE,     // home/logo button
    NC_PAD_BUTTON_LEFT_THUMB,  // pressing the left stick
    NC_PAD_BUTTON_RIGHT_THUMB,
    NC_PAD_BUTTON_UP,        // d-pad
    NC_PAD_BUTTON_RIGHT,
    NC_PAD_BUTTON_DOWN,
    NC_PAD_BUTTON_LEFT,
    NC_PAD_BUTTON_COUNT      // internal sentinel
} NcGamepadButton;

typedef enum NcGamepadAxis {
    NC_PAD_AXIS_LEFT_X = 0,
    NC_PAD_AXIS_LEFT_Y,
    NC_PAD_AXIS_RIGHT_X,
    NC_PAD_AXIS_RIGHT_Y,
    NC_PAD_AXIS_TRIGGER_LEFT,  // 0..1 (buttons below are not axes)
    NC_PAD_AXIS_TRIGGER_RIGHT, // 0..1
    NC_PAD_AXIS_COUNT
} NcGamepadAxis;

// Called with (gamepad index, connected?) whenever a gamepad is plugged in
// or removed; fires during nc_begin_drawing(). NULL disables the callback.
typedef void (*NcGamepadCallback)(int gamepad, bool connected);
void nc_set_gamepad_connect_callback(NcGamepadCallback callback);

bool nc_gamepad_connected(int gamepad);
const char *nc_gamepad_name(int gamepad); // NULL when not connected

bool nc_gamepad_button_down(int gamepad, NcGamepadButton button);
bool nc_gamepad_button_up(int gamepad, NcGamepadButton button);
bool nc_gamepad_button_pressed(int gamepad, NcGamepadButton button);
bool nc_gamepad_button_released(int gamepad, NcGamepadButton button);

// Axis value: sticks -1..1 (a small deadzone is applied, see below),
// triggers 0..1.
float nc_gamepad_axis(int gamepad, NcGamepadAxis axis);

// Add SDL-style mappings (one per line). Player slots are assigned in
// connection order, can be reassigned, and are freed on disconnect.
#define NC_MAX_GAMEPADS 16
bool nc_update_gamepad_mappings(const char *mappings);
int nc_gamepad_count(void);
int nc_player_gamepad(int player); // -1 when unassigned
bool nc_assign_gamepad(int player, int gamepad); // -1 clears a player
// Optional SDL3 driver: unsupported devices return false or -1.
bool nc_gamepad_rumble(int gamepad, float low, float high, unsigned milliseconds);
bool nc_gamepad_gyro(int gamepad, NcVec3 *radians_per_second);
int nc_gamepad_battery(int gamepad); // percentage, -1 if unknown

// Deadzone applied to stick axes; 0.15 by default. Values inside the
// deadzone report as 0.
void nc_set_gamepad_deadzone(float deadzone);

// Desktop input. Committed UTF-8 (including IME commits) and copied drop
// paths are valid through the current frame. The clipboard is platform-owned.
const char *nc_text_input(void);
const char *nc_ime_preedit(void); // empty when managed entirely by the OS
const char *nc_get_clipboard_text(void);
bool nc_set_clipboard_text(const char *utf8);
int nc_dropped_file_count(void);
const char *nc_dropped_file(int index);
NcVec2 nc_get_mouse_delta(void);
bool nc_capture_mouse(bool captured, bool raw); // raw requires capture
bool nc_raw_mouse_supported(void);
bool nc_set_custom_cursor(NcImage image, int hot_x, int hot_y); // empty image resets

typedef enum NcGesture {
    NC_GESTURE_TAP, NC_GESTURE_DRAG, NC_GESTURE_SWIPE,
    NC_GESTURE_PINCH, NC_GESTURE_ROTATE, NC_GESTURE_COUNT
} NcGesture;

typedef struct NcGestures {
    bool active[NC_GESTURE_COUNT];
    NcVec2 position, delta, travel; // logical pixels
    float pinch, rotation; // change in span (pixels) and clockwise radians
} NcGestures;
NcGestures nc_get_gestures(void);
bool nc_gesture(NcGesture gesture);

// Named actions combine up to eight bindings. Axis directions select one
// half of a stick. A gamepad index of -1 accepts any connected controller.
typedef enum NcBindingType {
    NC_BIND_KEY, NC_BIND_MOUSE, NC_BIND_BUTTON, NC_BIND_AXIS,
    NC_BIND_AXIS_POSITIVE, NC_BIND_AXIS_NEGATIVE, NC_BIND_GESTURE
} NcBindingType;
typedef struct NcBinding {
    NcBindingType type;
    int code; // NcKey, NcMouseButton, NcGamepadButton, NcGamepadAxis or NcGesture
    int gamepad;
} NcBinding;
bool nc_bind_action(const char *name, NcBinding binding);
bool nc_unbind_action(const char *name); // remove all bindings for name
bool nc_action_binding(const char *name, int index, NcBinding *out);
float nc_action_value(const char *name); // strongest input, signed for NC_BIND_AXIS
bool nc_action_down(const char *name); // magnitude >= 0.5
bool nc_action_pressed(const char *name);
bool nc_action_released(const char *name);
bool nc_save_actions(const char *path);
bool nc_load_actions(const char *path); // replace only after validating the whole file

// In-memory recording. The caller owns the array until stopped or finished.
// One snapshot per nc_begin_drawing; zero-initialized frames can also be
// supplied by tests. No clipboard, file paths or system/window commands.
typedef struct NcPadSample {
    bool connected, buttons[NC_PAD_BUTTON_COUNT];
    float axes[NC_PAD_AXIS_COUNT];
} NcPadSample;
typedef struct NcInputFrame {
    bool keys[NC_KEY_COUNT], buttons[NC_MOUSE_BUTTON_COUNT];
    NcVec2 mouse, delta, wheel;
    int touch_count;
    NcTouch touches[NC_MAX_TOUCHES];
    NcPadSample pads[NC_MAX_GAMEPADS];
    char text[512];
    float seconds; // gesture clock, not the game's frame timer
} NcInputFrame;
bool nc_record_input(NcInputFrame *frames, int capacity);
bool nc_replay_input(const NcInputFrame *frames, int count);
int nc_input_frame_count(void); // recorded or played since start, retained at stop
bool nc_input_recording(void);
bool nc_input_replaying(void);
void nc_stop_input(void);

// Optional SDL3 tool windows. A tool presents a caller-owned RGBA image;
// it does not switch the main renderer or redirect the main input queries.
typedef struct NcToolWindow { unsigned id; } NcToolWindow;
typedef struct NcToolInput {
    int width, height;
    bool close_requested, focused;
    NcVec2 mouse, wheel;
    bool buttons[NC_MOUSE_BUTTON_COUNT];
    char text[512], preedit[512];
} NcToolInput;
NcToolWindow nc_open_tool_window(int width, int height, const char *title);
bool nc_tool_input(NcToolWindow window, NcToolInput *out);
bool nc_present_tool_window(NcToolWindow window, NcImage image);
void nc_close_tool_window(NcToolWindow window);

//----------------------------------------------------------------------------------
// 3D: camera
//----------------------------------------------------------------------------------

typedef enum NcCameraProjection {
    NC_CAMERA_PERSPECTIVE = 0,
    NC_CAMERA_ORTHOGRAPHIC
} NcCameraProjection;

typedef struct NcCamera3D {
    NcVec3 position;
    NcVec3 target;    // the point looked at
    NcVec3 up;        // usually (0, 1, 0)
    float fov_y;      // vertical field of view, degrees (perspective only)
    NcCameraProjection projection;
} NcCamera3D;

// Update each frame with the current camera and listener velocity (m/s).
bool nc_set_audio_listener(NcCamera3D camera, NcVec3 velocity);

// Draw the world through a 3D camera. Everything between these two calls
// is 3D geometry; 2D drawing (HUD, text) resumes after nc_end_mode3d().
// Depth testing is enabled during mode3d and disabled after.
// Draw the background after clearing, before entering 3D mode.
bool nc_draw_skybox(NcCubemap sky, NcCamera3D camera);
void nc_begin_mode3d(NcCamera3D camera);
void nc_end_mode3d(void);

// These controls apply inside a 3D block and reset when it ends.
typedef enum NcCullMode {
    NC_CULL_NONE = 0, NC_CULL_BACK, NC_CULL_FRONT
} NcCullMode;

void nc_set_depth_test(bool enabled);
void nc_set_depth_write(bool enabled);
void nc_set_cull_mode(NcCullMode mode);
void nc_set_wireframe(bool enabled); // diagnostic triangle outlines

// Where a world point appears on the screen, in window coordinates.
// Points behind the camera return (-1, -1).
NcVec2 nc_world_to_screen3d(NcCamera3D camera, NcVec3 world);

//----------------------------------------------------------------------------------
// 3D: meshes and models
//----------------------------------------------------------------------------------

// Interleaved 3D vertex: position, normal, UV, tint color.
typedef struct NcVertex3D {
    float x, y, z;
    float nx, ny, nz;
    float u, v;
    float r, g, b, a;
} NcVertex3D; // 12 floats

typedef struct NcBounds3 {
    NcVec3 min, max;
} NcBounds3;

typedef struct NcMesh {
    unsigned int vbo;   // renderer buffers, zero if invalid
    unsigned int ibo;
    int vertex_count;
    int index_count;
    NcBounds3 bounds; // local-space bounds
    unsigned int token; // resource-table handle (index + generation)
} NcMesh;

// A model: one or more meshes plus a shared material texture (white when
// unset). The texture is owned by the model and released with it.
typedef struct NcModel {
    NcMesh *meshes;
    int mesh_count;
    NcTexture material; // fallback for untextured models
    void *scene;        // owned scene data for glTF and GLB
    NcTexture *mesh_textures; // optional OBJ material maps, one per mesh
    unsigned int token; // resource-table handle (index + generation)
} NcModel;

// Upload indexed triangles. Positions, normals, UVs and colors are floats.
NcMesh nc_upload_mesh(const NcVertex3D *vertices, int count, const unsigned int *indices,
                      int index_count);
// Mesh level-of-detail generation from CPU-side source data (the same
// arrays that fed nc_upload_mesh): vertices cluster to a grid whose cell
// size is the source bounds' largest extent times `factor` (0.05..0.9,
// clamped; 0.3 removes roughly two thirds, 0.8 collapses most of it),
// snapping to cell centers, welding duplicates and dropping degenerate
// triangles. The result is a fresh uploaded mesh (own token); the source
// arrays are untouched. Returns an empty mesh on invalid arguments.
// Typical use: decimate once at load, then pick per frame.
NcMesh nc_mesh_decimate(const NcVertex3D *vertices, int vertex_count,
                         const unsigned int *indices, int index_count, float factor);
// Distance-based LOD pick: returns the high mesh inside `near` world units
// of the camera, the low mesh beyond `far`, and whichever is closer in
// between (a two-level rule; pairs with nc_mesh_decimate).
NcMesh nc_lod_pick(NcMesh high, NcMesh low, NcCamera3D camera, NcVec3 center,
                   float near, float far);

// Replace vertex/index data with a DIFFERENT size on the same mesh handle.
// GPU buffers grow geometrically and are reused when the new data fits, so
// a voxel chunk rebuilt each frame keeps its handle and usually its storage.
// Bounds are recomputed. Works on an empty (zeroed) mesh to grow it into
// existence. Returns false (and no-ops) on stale or invalid arguments.
bool nc_resize_mesh(NcMesh *mesh, const NcVertex3D *vertices, int vertex_count,
                    const unsigned int *indices, int index_count);
bool nc_update_mesh_vertices(NcMesh *mesh, const NcVertex3D *vertices, int count);
bool nc_generate_normals(NcVertex3D *vertices, int count, const unsigned int *indices,
                         int index_count);
bool nc_generate_tangents(const NcVertex3D *vertices, int count, const unsigned int *indices,
                          int index_count, NcVec4 *out);
NcBounds3 nc_transform_bounds(NcBounds3 bounds, NcMat4 transform);
bool nc_bounds_in_frustum(NcBounds3 bounds, NcMat4 view_projection);

//----------------------------------------------------------------------------------
// Ray and voxel helpers (pure math, no engine state)
//----------------------------------------------------------------------------------

// Integer voxel coordinate.
typedef struct NcIVec3 {
    int x, y, z;
} NcIVec3;

// Result of a ray cast. hit is false when nothing was hit; distance is
// from the ray origin along the direction (always >= 0); cell is the
// integer voxel for voxel and AABB queries (otherwise unused); normal is the
// face normal of the hit (pointing back toward the ray origin).
typedef struct NcRayHit {
    bool hit;
    float distance;
    NcVec3 point;
    NcIVec3 cell;
    NcVec3 normal;
} NcRayHit;

// Ray (origin + normalized direction + max distance) vs an AABB. Works
// outside a window; returns hit=false for degenerate rays.
NcRayHit nc_ray_vs_aabb(NcVec3 origin, NcVec3 direction, NcBounds3 bounds,
                         float max_distance);

//----------------------------------------------------------------------------------
// Collision and navigation. CPU only. Touching counts as overlap.
//----------------------------------------------------------------------------------

bool nc_point_in_rect(NcVec2 p, NcRect r);
bool nc_rects_overlap(NcRect a, NcRect b);
bool nc_point_in_circle(NcVec2 p, NcVec2 center, float radius);
bool nc_circles_overlap(NcVec2 a, float ra, NcVec2 b, float rb);
bool nc_circle_vs_rect(NcVec2 center, float radius, NcRect r);
bool nc_point_in_triangle(NcVec2 p, NcVec2 a, NcVec2 b, NcVec2 c);
bool nc_circle_vs_triangle(NcVec2 p, float radius, NcVec2 a, NcVec2 b, NcVec2 c);
bool nc_point_in_capsule2d(NcVec2 p, NcVec2 a, NcVec2 b, float radius);
bool nc_point_in_box(NcVec3 p, NcBounds3 box);
bool nc_boxes_overlap(NcBounds3 a, NcBounds3 b);
bool nc_point_in_sphere(NcVec3 p, NcVec3 center, float radius);
bool nc_spheres_overlap(NcVec3 a, float ra, NcVec3 b, float rb);
bool nc_sphere_vs_box(NcVec3 center, float radius, NcBounds3 box);
bool nc_sphere_vs_capsule(NcVec3 center, float radius, NcVec3 a, NcVec3 b, float cap_radius);
bool nc_capsules_overlap(NcVec3 a, NcVec3 b, float radius, NcVec3 c, NcVec3 d, float other_radius);
bool nc_sphere_vs_triangle(NcVec3 center, float radius, NcVec3 a, NcVec3 b, NcVec3 c);

// Directions are normalized internally. 2D results have z = 0.
// Sweeps report the moving center at first contact and distance traveled.
NcRayHit nc_ray_vs_rect(NcVec2 origin, NcVec2 direction, NcRect rect, float limit);
NcRayHit nc_ray_vs_circle(NcVec2 origin, NcVec2 direction, NcVec2 center, float radius, float limit);
NcRayHit nc_ray_vs_sphere(NcVec3 origin, NcVec3 direction, NcVec3 center, float radius, float limit);
NcRayHit nc_ray_vs_triangle(NcVec3 origin, NcVec3 direction, NcVec3 a, NcVec3 b, NcVec3 c, float limit);
NcRayHit nc_sweep_rect(NcRect moving, NcVec2 delta, NcRect target);
NcRayHit nc_sweep_box(NcBounds3 moving, NcVec3 delta, NcBounds3 target);
NcRayHit nc_sweep_circle(NcVec2 center, float radius, NcVec2 delta, NcVec2 target, float target_radius);
NcRayHit nc_sweep_sphere(NcVec3 center, float radius, NcVec3 delta, NcVec3 target, float target_radius);

// Screen coordinates relative to the viewport's top left. CPU mesh data uses
// the same indexed triangles as nc_upload_mesh. Optional triangle is zero-based.
bool nc_pick_ray(NcCamera3D camera, NcVec2 screen, int width, int height,
                 NcVec3 *origin, NcVec3 *direction);
NcRayHit nc_ray_vs_mesh(NcVec3 origin, NcVec3 direction, float limit,
                        const NcVertex3D *vertices, int count, const unsigned *indices,
                        int index_count, NcMat4 transform, int *triangle);

// Immutable index owns a copy of the boxes. Grid and quadtree partition XY,
// all three filter XYZ. Use z = 0 for 2D. Only the grid requires a cell size.
typedef enum NcSpatialKind { NC_SPATIAL_GRID, NC_SPATIAL_QUADTREE, NC_SPATIAL_BVH } NcSpatialKind;
typedef struct NcSpatialIndex NcSpatialIndex;
NcSpatialIndex *nc_build_spatial_index(NcSpatialKind kind, const NcBounds3 *boxes,
                                       int count, float cell_size);
void nc_free_spatial_index(NcSpatialIndex *index);
// Return total hits, writing at most capacity original indices. NULL/0 counts.
int nc_query_spatial(const NcSpatialIndex *index, NcBounds3 region, int *out, int capacity);
int nc_query_spatial_ray(const NcSpatialIndex *index, NcVec3 origin, NcVec3 direction,
                         float limit, int *out, int capacity);

// Graph nodes are 0..count-1. Enumerate neighbors by ordinal from 0, return
// -1 to end. At most count edges per node. Costs are nonnegative. NULL heuristic selects Dijkstra.
// Return path length including endpoints, zero on failure. Short buffers
// are left untouched. Grid uses row-major indices, nonzero cells are blocked.
typedef int (*NcNeighbor)(int node, int ordinal, float *cost, void *user);
typedef float (*NcHeuristic)(int node, int goal, void *user);
int nc_astar(int count, int start, int goal, NcNeighbor neighbor, NcHeuristic heuristic,
             void *user, int *path, int capacity);
int nc_grid_path(const unsigned char *blocked, int width, int height, int start, int goal,
                 bool diagonal, int *path, int capacity);

// Walkable triangles in world space. Neighbor across each edge or -1 at
// a boundary. Returns a corridor of triangle indices, using centroid costs.
typedef struct NcNavTriangle {
    NcVec3 vertices[3];
    int neighbors[3];
} NcNavTriangle;
int nc_navmesh_path(const NcNavTriangle *mesh, int count, int start, int goal,
                    int *path, int capacity);

// Optional nocturne_physics library. Disks have uniform density. Zero inverse
// mass fixes a disk in place. Walls are static axis-aligned rectangles.
typedef struct NcBody2D {
    NcVec2 position, velocity;
    float radius, inverse_mass, angle, angular_velocity; // radians, radians/sec
} NcBody2D;
typedef struct NcPhysics2D {
    NcVec2 gravity;
    float restitution, friction; // bounce 0..1, nonnegative Coulomb coefficient
    int substeps; // 1..128
} NcPhysics2D;
bool nc_step_physics2d(NcPhysics2D settings, NcBody2D *bodies, int count,
                       const NcRect *walls, int wall_count, float seconds);

// Ray vs a voxel grid using DDA (Amanatides & Woo): steps cell by cell, so
// the cost is proportional to cells crossed, not grid size. `solid` is
// queried per cell (return true to stop); user is passed back. Returns the
// first solid cell, the hit point, the entry face normal and the distance.
typedef bool (*NcVoxelSolid)(int x, int y, int z, void *user);
NcRayHit nc_ray_voxel(NcVec3 origin, NcVec3 direction, float max_distance,
                      NcVoxelSolid solid, void *user);

// AABB (a moving body) swept by delta through a voxel world: resolves the
// motion against solid cells axis by axis (move X, resolve, move Y, resolve,
// move Z, resolve) and returns the corrected box plus which faces hit.
// Penetrations up to a whole cell are pushed out. `solid` as above.
typedef struct NcSweepResult {
    NcBounds3 box;        // the box after the resolved motion
    bool hit_x, hit_y, hit_z;
} NcSweepResult;
NcSweepResult nc_sweep_aabb(NcBounds3 box, NcVec3 delta,
                            NcVoxelSolid solid, void *user);
// Adjacent compatible filled meshes are instanced automatically when supported.
void nc_draw_mesh(NcMesh mesh, NcMat4 transform, NcTexture texture, NcColor tint);
NcMesh nc_gen_mesh_heightmap(NcImage heights, NcVec3 size);

NcMesh nc_gen_mesh_cube(void);     // 1x1x1, centered
NcMesh nc_gen_mesh_sphere(int segments); // radius 1 (segments 0 = 24)
NcMesh nc_gen_mesh_plane(int slices);    // 1x1 on the XZ plane (ground)
NcMesh nc_gen_mesh_cylinder(int segments); // radius 1, height 1, on Y
NcMesh nc_load_mesh_from_obj(const char *path); // .obj (positions, UVs, normals)
void nc_unload_mesh(NcMesh mesh);

// Draw one mesh at many transforms. Pass a zero texture to use white.
// On older hardware and in wireframe mode each instance is drawn separately.
bool nc_is_instancing_supported(void);
void nc_draw_mesh_instanced(NcMesh mesh, NcTexture texture, const NcMat4 *transforms,
                            int count, NcColor tint);

// Many-mesh scene path. Pass an array of draws (mesh + transform + texture
// + tint); nc_draw_scene culls against the current 3D camera (frustum, plus
// distance from max_distance when > 0), buckets what survives by mesh and
// texture so each bucket becomes one instanced draw call, and preserves
// submission order inside a bucket. Bounds are taken from mesh.bounds
// transformed by `transform` (no per-mesh bounds field needed). A NULL
// entries pointer or a zero count is a safe no-op. Returns the number of
// draws actually submitted (after culling).
typedef struct NcMeshDraw {
    NcMesh mesh;
    NcMat4 transform;   // model matrix (bounds are transformed by it)
    NcTexture texture;  // zero texture = white
    NcColor tint;
    // Optional per-draw center + radius override for culling; leave radius
    // <= 0 to use mesh.bounds under `transform`.
    NcVec3 bounds_center;
    float bounds_radius;
} NcMeshDraw;
int nc_draw_scene(const NcMeshDraw *entries, int count, float max_distance);

// Texture-atlas-friendly draw. The caller supplies CPU-side vertices and
// indices (voxel chunks usually keep them anyway); UVs are remapped into
// the atlas `tile` rect (0..1 units) before upload. All entries sharing the
// atlas texture are submitted consecutively so the renderer batches them.
typedef struct NcAtlasMesh {
    NcVertex3D *vertices; // caller-owned CPU copy, UVs in 0..1 units
    int vertex_count;
    unsigned int *indices; // caller-owned CPU copy
    int index_count;
    NcBounds3 bounds;      // local bounds of the vertices
} NcAtlasMesh;
typedef struct NcAtlasDraw {
    NcAtlasMesh mesh;
    NcMat4 transform;
    NcTexture texture;    // the atlas
    NcRectF tile;         // sub-rectangle inside the atlas (0..1 units)
    NcColor tint;
} NcAtlasDraw;
int nc_draw_scene_atlas(const NcAtlasDraw *entries, int count, float max_distance);

// Load a .gltf, .glb or .obj. A texture named the same as the obj but
// ending in .png (model.obj -> model.png) is loaded as its material if
// present. Otherwise the model draws untextured (white).
NcModel nc_load_model(const char *path);
// Self-contained glTF or GLB. The caller can release the bytes after loading.
NcModel nc_load_gltf_from_memory(const void *data, int bytes);
void nc_unload_model(NcModel model);

// Scene queries use the current pose before the draw-time model transform.
int nc_get_model_node_count(NcModel model);
const char *nc_get_model_node_name(NcModel model, int node);
int nc_get_model_node_parent(NcModel model, int node);
NcMat4 nc_get_model_node_transform(NcModel model, int node);
int nc_get_model_camera_count(NcModel model);
bool nc_get_model_camera(NcModel model, int index, NcCamera3D *camera);
int nc_get_model_animation_count(NcModel model);
const char *nc_get_model_animation_name(NcModel model, int clip);
float nc_get_model_animation_duration(NcModel model, int clip);
bool nc_sample_model_animation(NcModel model, int clip, float seconds, bool loop);
bool nc_blend_model_animations(NcModel model, int first, float first_time,
                               int second, float second_time, float weight, bool loop);
void nc_reset_model_pose(NcModel model);

// Zero-initialize a player, call nc_play_model_clip, then advance once per frame.
// Set root_node to -1 to leave motion in the pose. Otherwise consume root_delta.
typedef struct NcModelPlayer {
    int clip, previous, root_node;
    float time, previous_time, fade_time, fade_duration;
    bool playing, loop, previous_loop, finished;
    NcVec3 root_delta;
} NcModelPlayer;

bool nc_play_model_clip(NcModel model, NcModelPlayer *player, int clip,
                        bool loop, float fade_seconds, int root_node);
bool nc_update_model_player(NcModel model, NcModelPlayer *player, float dt);

// The state and transition arrays are borrowed and must outlive the machine.
typedef struct NcModelState {
    int clip;
    bool loop;
} NcModelState;

#define NC_MODEL_ANY_STATE (-1)
typedef struct NcModelTransition {
    int from, to;                 // state indices, or NC_MODEL_ANY_STATE for from
    uint32_t required, forbidden; // input bits that must be set or clear
    float minimum_time;           // seconds in the state, including completed loops
    float fade_seconds;
    bool on_finish;               // wait for the current non-looping clip to finish
} NcModelTransition;

typedef struct NcModelMachine {
    NcModelPlayer player;
    const NcModelState *states;
    const NcModelTransition *rules;
    int state_count, rule_count, state;
    float elapsed;
    void *scene;
} NcModelMachine;

// Use root_node = -1 to keep root motion in the pose. The first matching rule
// wins at the start of each update. A rule never re-enters the current state.
bool nc_start_model_machine(NcModel model, NcModelMachine *machine,
                            const NcModelState *states, int state_count,
                            const NcModelTransition *rules, int rule_count,
                            int initial, int root_node);
bool nc_update_model_machine(NcModel model, NcModelMachine *machine,
                             uint32_t inputs, float dt);

void nc_draw_model(NcModel model, NcVec3 position, float scale, NcColor tint);
void nc_draw_model_ex(NcModel model, NcVec3 position, NcVec3 rotation_deg,
                      float scale, NcColor tint);

//----------------------------------------------------------------------------------
// 3D: primitives and lines
//----------------------------------------------------------------------------------

// Sizes are full extents (a size of 2 gives a 1-unit half-extent).
void nc_draw_cube(NcVec3 center, NcVec3 size, NcColor color);
void nc_draw_sphere(NcVec3 center, float radius, NcColor color);
void nc_draw_cylinder(NcVec3 center, float radius, float height, NcColor color);
void nc_draw_plane(NcVec3 center, NcVec2 size, NcColor color); // ground plane
// Line between two points, thickness in world units (a thin box).
void nc_draw_line3d(NcVec3 start, NcVec3 end, float thickness, NcColor color);
// Grid of lines on the XZ plane centered at the origin.
void nc_draw_grid(int slices, float spacing);
// Screen-aligned and surface-aligned textured quads. Sizes are full world extents.
void nc_draw_billboard(NcTexture texture, NcVec3 center, NcVec2 size, NcColor tint);
void nc_draw_decal(NcTexture texture, NcVec3 center, NcVec3 normal, NcVec2 size,
                   float rotation_deg, NcColor tint);
// Linear distance fog. Pass end <= start to disable.
void nc_set_fog(NcColor color, float start, float end);

//----------------------------------------------------------------------------------
// 3D: lighting
//----------------------------------------------------------------------------------

#define NC_MAX_LIGHTS 64

typedef enum NcLightType {
    NC_LIGHT_DIRECTIONAL = 0, // shines from a direction (like the sun)
    NC_LIGHT_POINT,               // shines from a position, fading with range
    NC_LIGHT_SPOT                 // cone from a position toward a direction
} NcLightType;

typedef struct NcLight {
    bool enabled;
    NcLightType type;
    NcVec3 position;  // point / spot lights
    NcVec3 direction; // directional (normalized internally) / spot aim
    NcColor color;
    float range;      // point/spot falloff distance (0 = infinite)
    float angle;      // spot half-angle in radians (ignored otherwise)
} NcLight;

// Environment light that is everywhere; default dark blue-gray.
void nc_set_ambient_light(NcColor color);

// PBR material parameters for subsequent 3D draws (glTF
// metallic-roughness): metallic 0..1 (0 = dielectric, 1 = metal),
// roughness 0..1, specular scale on the Cook-Torrance specular term.
// Defaults (0, 0.5, 1) keep the classic Blinn-Phong-like response.
void nc_set_material(float metallic, float roughness, float specular);

// PBR texture maps (glTF metallic-roughness). A map that is zero is off.
// The normal map perturbs shading normals; the ORM map packs occlusion
// (R), roughness (G), metallic (B) as glTF's standard packing; the
// emissive map adds its RGB * emissive_factor on top of lit color.
typedef struct NcMaterialMaps {
    NcTexture normal;
    NcTexture orm;      // R: ambient occlusion, G: roughness, B: metallic
    NcTexture emissive;
    NcColor emissive_factor; // multiplied with the emissive map
} NcMaterialMaps;
// Sets the maps used by subsequent 3D draws; NULL or all-zero disables.
// The engine binds them on texture units 3 (normal), 4 (ORM) and
// 5 (emissive) next to the base color on unit 0.
void nc_set_material_maps(const NcMaterialMaps *maps);

// Image-based lighting: an environment cubemap whose mipmap-blended
// samples act as the specular environment and whose average color adds
// diffuse ambient. strength 0 disables (default). The cubemap is sampled
// on texture unit 1 and must stay valid while in use.
void nc_set_ibl(NcCubemap environment, float strength);

// Directional shadow mapping. Call nc_begin_shadow_pass(light_direction,
// center, extents) inside a 3D block to re-record the next draws from the
// sun's viewpoint into a depth map; nc_end_shadow_pass() returns to the
// camera, and subsequent draws shade against the recorded depth
// (strength 0..1, 0 disables). One cascade covering `extents` world units
// around `center`; enough for a scene the size of the field of view.
bool nc_begin_shadow_pass(NcVec3 light_direction, NcVec3 center, float extents);
void nc_end_shadow_pass(float strength);

// Cascaded shadow maps for a directional light: `splits` (1..4) cascades
// recorded side by side in one depth atlas, each split fitted around a
// slice of view depth. Split boundaries are at (i/splits)^1.5 times
// (camera-to-center distance + extents). Near tiles follow
// the view, and the final tile covers the entire box around center. Fragment
// view depth selects the tile without blending. The scene draws once per
// cascade between this begin and the usual nc_end_shadow_pass(strength);
// with splits = 1 this is exactly nc_begin_shadow_pass.
bool nc_begin_cascaded_shadow_pass(NcVec3 light_direction, NcVec3 center,
                                   float extents, const NcCamera3D *camera, int splits);
// Between the cascaded begin and the end, nc_next_shadow_cascade()
// advances to the next split (returns false after the last), re-aiming
// the depth pass at its tile. Call it after each scene record.
bool nc_next_shadow_cascade(void);

// Spot and point shadows: one perspective depth map per pass recorded the
// same way. A spot pass renders the cone from `position` toward
// `direction` (half-angle `angle`, reach `range`); a point pass renders
// ONE face of the light's surroundings (six passes give a full cubemap;
// scenes usually need the face that faces the camera). Both sample like
// the directional map: the recorded light must still be enabled, and its
// type/position/direction select which shader light the map applies to.
bool nc_begin_spot_shadow_pass(NcVec3 position, NcVec3 direction, float angle, float range);
bool nc_begin_point_shadow_pass(NcVec3 position, NcVec3 face, float range);
// end_shadow_pass(strength) closes any of the three passes.

// Read the last shadow pass's depth map directly from its texture: the
// nearest recorded occluder per texel as 0 (everything at the far plane)
// to 1 (at the near plane). Returns the number of floats written, 0 when
// no pass has recorded (or a non-GL backend is active). `count` floats go
// to `out` row by row from the bottom left; the map is square with
// nc_shadow_map_size() texels per side. This exists so shadow output can
// be verified without framebuffer readback (which is unreliable after
// mid-frame FBO rebinds on llvmpipe): occluders recorded in a pass read
// as depth < 1, empty texels stay at the cleared 1.
int nc_read_shadow_depth(float *out, int count);
int nc_shadow_map_size(void);

// Set a light slot (0..NC_MAX_LIGHTS-1). Unused slots are off.
void nc_set_light(int index, NcLight light);

// Number of enabled lights in the table (0 when no window / mode3d off).
// The shader shades the 8 most relevant lights per draw: every enabled
// directional light first (in slot order), then point lights by a
// contribution score, so scenes with more than NC_LIGHT_BATCH lights
// degrade gracefully instead of dropping later slots entirely.
int nc_light_count(void);
#define NC_LIGHT_BATCH 8

// Helpers that fill in sensible defaults.
NcLight nc_make_directional_light(NcVec3 direction, NcColor color);
NcLight nc_make_point_light(NcVec3 position, NcColor color, float range);
NcLight nc_make_spot_light(NcVec3 position, NcVec3 direction, NcColor color,
                           float angle, float range);

// Optional scene hierarchy. Parents precede children, -1 denotes a root.
// A node with no mesh is a transform group. Hidden nodes hide their subtree.
typedef struct NcSceneNode {
    int parent;
    bool hidden;
    NcMeshDraw local;
} NcSceneNode;
int nc_draw_scene_graph(const NcSceneNode *nodes, int count, float max_distance);

// Lighting coordinates are relative to the sprite's unscaled top-left in pixels.
typedef struct NcSpriteLight {
    NcVec3 position;
    float radius;
    NcColor color;
} NcSpriteLight;
bool nc_draw_lit_sprite(NcTexture diffuse, NcTexture normals, NcRect dest, NcColor ambient,
                        const NcSpriteLight *lights, int count);
// Composite the target's color and depth into the current drawing surface.
bool nc_draw_ssao(NcRenderTexture source, float radius_pixels, float strength);

// Orthogonal Tiled maps. The loader owns tileset textures. Layer indices are zero-based.
typedef struct NcTileMap NcTileMap;
typedef struct NcTileLayer {
    const char *name;
    int width, height;
    NcVec2 offset;
    float opacity;
    bool visible;
} NcTileLayer;
NcTileMap *nc_load_tilemap(const char *path);
void nc_unload_tilemap(NcTileMap *map);
int nc_tilemap_layer_count(const NcTileMap *map);
NcTileLayer *nc_tilemap_layer(NcTileMap *map, int layer);
unsigned nc_tile_gid(const NcTileMap *map, int layer, int x, int y);
void nc_update_tilemap(NcTileMap *map, float seconds);
// Pass NULL to cull using the current camera and target, otherwise a visible world-space rectangle.
int nc_draw_tilemap(const NcTileMap *map, const NcRect *view);
bool nc_tilemap_collides(const NcTileMap *map, int layer, NcRect box);

// UTF-8 byte lengths. Decode consumes one byte and returns U+FFFD on errors.
int nc_utf8_decode(const char *s, int bytes, int *codepoint);
int nc_utf8_encode(int codepoint, char out[5]);
int nc_utf8_length(const char *text);
bool nc_utf8_valid(const char *text);
typedef enum NcTextAlign { NC_TEXT_LEFT, NC_TEXT_CENTER, NC_TEXT_RIGHT } NcTextAlign;
typedef struct NcTextSpan {
    const char *text;
    float size;
    NcColor color;
} NcTextSpan;
typedef struct NcTextStyle {
    const NcFont *fonts; // fallback order, zero count uses the built-in font
    int count;
    float width, line_spacing;
    NcTextAlign align;
} NcTextStyle;
NcFont nc_load_sdf_font(const char *path, int size, const int *codepoints, int count);
// Read an msdf-atlas-gen JSON descriptor and its matching PNG.
NcFont nc_load_msdf_font(const char *json_path, const char *image_path);
NcVec2 nc_measure_rich_text(const NcTextSpan *spans, int count, NcTextStyle style);
NcVec2 nc_draw_rich_text(const NcTextSpan *spans, int count, NcTextStyle style, NcVec2 origin);
// Optional system shaping. Cache the returned texture until text/style changes.
bool nc_text_shaping_available(void);
NcTexture nc_shape_text(const NcTextSpan *spans, int count, const char *families,
                        float width, NcTextAlign align);

#ifdef __cplusplus
}
#endif

#endif // NOCTURNE_H
