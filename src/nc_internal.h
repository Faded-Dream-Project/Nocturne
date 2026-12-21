/*
    nc_internal.h - shared state and internal API of Nocturne

    Internal only; never installed, never included by users.
    Internal functions are prefixed nc__ (double underscore).
*/

#ifndef NC_INTERNAL_H
#define NC_INTERNAL_H

// POSIX APIs used by the library (nanosleep for frame pacing, dlopen for the
// GL loader, ...). Must come before any libc header is pulled in. Every
// Nocturne source file includes this header first.
#define _POSIX_C_SOURCE 200809L

#include <stdarg.h>
#include <string.h>

#define GLFW_INCLUDE_NONE // we load OpenGL ourselves, do not pull system GL headers
#include <GLFW/glfw3.h>

#ifdef __EMSCRIPTEN__
#define NC_GLES3
#endif

#include <stddef.h>

#include "nocturne.h"
#ifdef NC_NATIVE
#include "nc_native.h"
#endif

//----------------------------------------------------------------------------------
// Global state
//----------------------------------------------------------------------------------

typedef struct NcState {
    NcCamera2D active_view;
    // Window / context
#ifdef NC_NATIVE
    bool window;
#else
    GLFWwindow *window;
#endif
    NcLifecycleCallback lifecycle;
    void *lifecycle_user;
    NcTouch touches[NC_MAX_TOUCHES];
    int touch_count;

    int window_width;             // client-area size in screen coordinates
    int window_height;
    unsigned int screen_fbo; // native drawable, zero on platforms with a default framebuffer
    int fb_width;                 // framebuffer size (differs on HiDPI)
    int fb_height;
    int saved_x, saved_y;        // windowed bounds while fullscreen
    int saved_width, saved_height;
    bool should_close;
    bool initialized;             // platform initialized
    bool ready;                   // window + GL context ready

    // Timing
    double time_prev_frame;       // time of the previous nc_end_drawing
    float frame_time;             // seconds between the last two frames
    double frame_wait;           // seconds to sleep for target FPS (1/fps)
    int target_fps;               // 0 = unlimited (default 60)
    bool vsync;
#ifdef NC_GPU
    int gpu_samples;
#endif
    int fps;                      // measured
    int fps_counter;              // frames since last FPS update
    double fps_time_start;

    // Input - keyboard
    bool keys_current[NC_KEY_COUNT];
    bool keys_previous[NC_KEY_COUNT];

    // Input - mouse
    bool mouse_current[NC_MOUSE_BUTTON_COUNT];
    bool mouse_previous[NC_MOUSE_BUTTON_COUNT];
    float mouse_x, mouse_y;

    // Screen-readback (nc_gl.c): true between nc_begin_drawing and
    // nc_end_drawing; reads then come from the live back buffer, while
    // post-swap reads fall back to the front when the back was flipped.
    bool drawing_open;
    float wheel_accum_y, wheel_accum_x; // filled by the scroll callback
    float wheel_frame_y, wheel_frame_x; // values reported for the current frame
} NcState;

// The one and only Nocturne state. All public functions go through this.
extern NcState nc;

//----------------------------------------------------------------------------------
// nc_core.c
//----------------------------------------------------------------------------------

void nc__log_raw(NcLogLevel level, const char *fmt, va_list args);

//----------------------------------------------------------------------------------
// nc_input.c
//----------------------------------------------------------------------------------

// Poll all input devices and refresh frame edge states. Called by
// nc_begin_drawing().
void nc__poll_input(void);

// GLFW->NcKey translation table.
int nc__key_from_glfw(int glfw_key);

// GLFW callbacks (registered by nc_open_window).
void nc__glfw_scroll_callback(GLFWwindow *window, double xoffset, double yoffset);
void nc__glfw_error_callback(int code, const char *description);

//----------------------------------------------------------------------------------
// nc_gamepad.c
//----------------------------------------------------------------------------------

// Poll all gamepads; called from nc__poll_input.
void nc__poll_gamepads(void);

// End-of-frame edge bookkeeping (like keyboard/mouse); called from
// nc_end_drawing.

// GLFW joystick connect/disconnect callback.
void nc__glfw_joystick_callback(int jid, int event);

//----------------------------------------------------------------------------------
// nc_gl.c
//----------------------------------------------------------------------------------

// Select a context before creating the window, then initialize the renderer.
NcMat4 nc__projection3d(NcCamera3D camera, float aspect);
void nc__shadow_cascades(NcVec3 direction, NcVec3 center, float extent, const NcCamera3D *camera,
                         int splits, NcMat4 views[4], float ends[4]);
#ifdef NC_GPU
void nc__gpu_present(void);
NcShader nc__gpu_shader(const char *vs, size_t vn, const char *fs, size_t fn);
#endif
void nc__gfx_window_hints(void);
bool nc__gfx_init(void);
void nc__gfx_shutdown(void);

// Shared GPU resources for generated meshes, imported skins and materials.
// Scene-path camera queries (dispatch table): active 3D view-projection
// and camera position; zeroed when mode3d is off.
NcMat4 nc__gfx_viewproj(void);
NcVec3 nc__gfx_camera_position(void);
int nc__glop_light_count(void);

unsigned int nc__gfx_buffer(const void *data, size_t bytes, bool indices);
bool nc__gfx_update_buffer(unsigned int buffer, const void *data, size_t bytes);
// (Re)allocate to `capacity` bytes and fill the first `bytes` (0 creates
// an empty buffer). Used by the resizable-mesh path.
unsigned int nc__gfx_buffer_storage(const void *data, size_t bytes, size_t capacity, bool indices);
void nc__gfx_free_buffer(unsigned int buffer);
void nc__gfx_sampler(NcTexture texture, int wrap_s, int wrap_t, int min_filter, int mag_filter);

// Copy pixels from the active target.
void nc__read_pixels_rgba(int x, int y, int width, int height, void *out);


//----------------------------------------------------------------------------------
// nc_draw2d.c / nc_draw3d.c
//----------------------------------------------------------------------------------

// Submit everything batched so far to the GPU. Called before swapping the
// buffers, before readback, and whenever batch state changes.
void nc__flush_mesh_batch(void);
void nc__flush_batch(void);

// 2D batch init (called from nc_open_window); needs a current GL context.
bool nc__draw2d_init(void);
void nc__draw2d_shutdown(void);

// Reset per-frame 2D state at nc_begin_drawing (blend, scissor, camera).
void nc__draw2d_begin_frame(void);

// White 1x1 texture used by shape drawing.
NcTexture nc__white_texture(void);

// Upload pixel data as a texture; shared by image/font modules.
unsigned int nc__upload_texture_rgba(const void *pixels, int width, int height,
                                     NcTextureFilter filter);

// Batch primitives shared by the shape/texture/font modules.
typedef struct NcVertex2D {
    float x, y;       // position, window/world pixels
    float r, g, b, a;  // color, 0..1
    float u, v;       // texture coordinates, 0..1 within the bound texture
} NcVertex2D;

NcVertex2D nc__vert(float x, float y, NcColor color, float u, float v);

// Append one quad/triangle to the batch (flushes automatically on state
// change or when full). Texture 0 = the white 1x1 texture.
void nc__batch_quad(unsigned int texture, const NcVertex2D v[4]);
void nc__batch_triangle(unsigned int texture, const NcVertex2D v[3]);

// Switch the batch transform (camera modes); flushes if it actually changed.
void nc__set_batch_matrix(const NcMat4 *matrix);

//----------------------------------------------------------------------------------
// Render statistics (counters live in nc_draw2d.c, where flushes happen)
//----------------------------------------------------------------------------------

// Filled by the 2D batch and the 3D mesh draws; reset by nc_begin_drawing.
extern NcRenderStats nc__stats;

void nc__stats_reset(void);

// Internal constant: pi, for degree/radian conversions inside the library.
#define NC_PI_INTERNAL 3.14159265358979323846

// Read a whole file into a malloc'd buffer (NULL + log on failure). The caller
// owns the buffer. Text files get no NUL terminator; binary is fine.
unsigned char *nc__read_file(const char *path, int *out_size);

//----------------------------------------------------------------------------------
// nc_mesh.c / nc_draw3d.c
//----------------------------------------------------------------------------------

// glTF ownership and drawing are private to the importer.
NcModel nc__load_obj_model(const char *path);
NcModel nc__load_m3d(const char *path);
const NcGlyph *nc__font_find_glyph(const NcFont *font, int codepoint);
typedef struct NcEffectParams {
    float params[4], ambient[4], lights[8][4], colors[8][4];
    unsigned auxiliary;
} NcEffectParams;
#ifdef NC_GPU
extern NcEffectParams nc__effect;
#endif
bool nc__effect_allowed(unsigned first, unsigned second);
void nc__effects_shutdown(void);
bool nc__begin_distance(NcTexture texture, NcFontMode mode, float smoothing);
void nc__end_effect(void);
NcModel nc__load_iqm(const char *path);
NcModel nc__load_gltf(const char *path);
void nc__free_gltf(NcModel model);

// nc_resource.c - generation-counter resource handles. Mesh, texture and
// model handles carry an index+generation pair validated against a shared,
// mutex-guarded slot table (see src/nc_resource.c for the threading note).
// A stale handle fails validation; callers turn that into a warning + no-op.
typedef enum NcResKindTag {
    // Values deliberately match the internal slot kinds in
    // src/nc_resource.c (1 = mesh, 2 = texture, 3 = model). Zero means
    // "inactive" in the slot table, so a tag of 0 would let the allocator
    // overwrite live mesh slots; keep them aligned.
    NC_RES_TAG_MESH = 1,
    NC_RES_TAG_TEXTURE = 2,
    NC_RES_TAG_MODEL = 3
} NcResKindTag;

// Owner records: what the table remembers for a live resource; the
// module's stale struct must still match these to validate.
typedef struct NcResMeshOwner {
    unsigned int vbo, ibo;      // GPU buffer ids as of registration
    int vertex_count, index_count;
    // Resizable-mesh capacities (bytes), 0 when the mesh was uploaded
    // through the fixed-size path.
    int vbo_capacity, ibo_capacity;
} NcResMeshOwner;

typedef struct NcResTextureOwner {
    unsigned int id;
    int width, height;
} NcResTextureOwner;

typedef struct NcResModelOwner {
    NcMesh *meshes;
    void *scene;
    int mesh_count;
} NcResModelOwner;

// nc_jobs.c - worker thread pool (see src/nc_jobs.c). Init on window open,
// shutdown joins the workers at close.
void nc__jobs_init(void);
void nc__jobs_shutdown(void);

// platform/gpu/renderer.c: link-time completeness witness for the native
// driver table (see the guard comment there). Never returns false.
bool nc__driver_complete(void);

void nc__res_init(void);
void nc__res_shutdown(void);
unsigned int nc__res_register(NcResKindTag kind, void *owner);
void *nc__res_validate(unsigned int handle, NcResKindTag kind);
void *nc__res_release(unsigned int handle, NcResKindTag kind);
// Moves a live handle's owner record (after the owning module rewrote the
// record in place); same handle, updated payload.
void *nc__res_rebind(unsigned int handle, NcResKindTag kind, void *owner);

// Model token minting/validation (implemented in nc_gfx.c on top of the
// resource table). Loaders mint; unload validates then retires.
NcModel nc__model_mint_token(NcModel model);
bool nc__model_token_live(const NcModel *model);
void nc__model_token_retire(NcModel *model);

// Mesh tokens (implemented in nc_mesh.c, same resource table).
unsigned int nc__mesh_mint_token(NcMesh mesh);
bool nc__mesh_token_live(const NcMesh *mesh);
void nc__mesh_token_retire(NcMesh *mesh);

// Texture tokens (implemented in nc_gfx.c, same resource table).
unsigned int nc__texture_mint_token(NcTexture texture);
bool nc__texture_token_live(const NcTexture *texture);
void nc__texture_token_retire(NcTexture *texture);

void nc__draw_gltf(NcModel model, NcMat4 transform, NcColor tint);
#define NC_SKIN_JOINTS 48
void nc__set_skin(unsigned int buffer, const NcMat4 *palette, int count);

// Temporary CPU-side mesh builder used by generators and the OBJ loader.
typedef struct NcMeshBuilder {
    NcVertex3D *vertices;
    int vertex_count;
    int vertex_capacity;
    unsigned int *indices;
    int index_count;
    int index_capacity;
} NcMeshBuilder;

void nc__mesh_builder_init(NcMeshBuilder *b);
void nc__mesh_builder_free(NcMeshBuilder *b);
void nc__mesh_builder_vertex(NcMeshBuilder *b, NcVertex3D v);
void nc__mesh_builder_index(NcMeshBuilder *b, unsigned int index);
// Upload a builder to the GPU; the builder can be freed afterwards.
NcBounds3 nc__mesh_bounds(const NcVertex3D *vertices, int count);
NcMesh nc__mesh_upload(const NcMeshBuilder *b);

// Internal mesh drawing (nc_draw3d.c): draws a mesh with a model transform,
// material texture (0 = white) and tint through the 3D shader. Only valid
// inside nc_begin_mode3d/nc_end_mode3d.
void nc__draw_mesh(const NcMesh *mesh, NcMat4 model, unsigned int texture,
                   NcColor tint, bool unlit);

// Re-bind the 2D vertex attributes after another pipeline touched them
// (called by nc_end_mode3d). Implemented in nc_draw2d.c.
void nc__bind_2d_attributes(void);

// True while inside begin/end_mode3d; 2D draws then log a warning and drop.
bool nc__mode3d_active(void);

// Primitives use shared unit meshes; created with the 2D renderer.
bool nc__draw3d_init(void);
void nc__draw3d_shutdown(void);

//----------------------------------------------------------------------------------
// nc_shader.c: custom shaders, render textures
//----------------------------------------------------------------------------------

// Lifecycle (called from nc_open_window / nc_close_window): a new GL
// context invalidates every shader program name and render target.
void nc__shader_init(void);
void nc__shader_shutdown(void);

// True while drawing goes to an nc_begin_texture_mode() target.
bool nc__texture_mode_active(void);
void nc__resolve_target(void);
void nc__restore_target(void);

// Pixel size of the current render target: the offscreen target when one
// is bound (returns true), else the window framebuffer (returns false).
bool nc__target_size(int *width, int *height);

// 2D batch integration (nc_draw2d.c): swap the batch's shader program.
// program 0 restores the built-in 2D shader; the locations are the
// program's uMvp / uTexture uniforms (-1 when absent; the GL driver then
// silently drops those uniform calls).
void nc__draw2d_set_shader_override(unsigned int program, int loc_mvp, int loc_texture);

// Recompute the default (no camera) projection for a target size and
// point the batch at it; used when entering/leaving texture mode. The
// offscreen flag flips the projection: offscreen storage is bottom-up in
// GL, so drawing with a flipped base keeps v=0 the "top" of every
// Nocturne texture (images and render targets alike).
void nc__draw_fullscreen_quad(NcTexture source, int width, int height);
void nc__draw2d_set_default_size(int width, int height, bool offscreen);

#endif // NC_INTERNAL_H
