# Nocturne API reference

Everything lives in the single header `nocturne.h`; this document is the
tour. Naming: types `NcXxx`, functions `nc_xxx` (queries `nc_get_xxx`,
setters `nc_set_xxx`), constants/enums `NC_XXX`. All functions are safe to
call before a window exists or with invalid handles: they log and become
no-ops instead of crashing.

**Contents:** [Core](#core) · [Native hosts](#native-hosts) · [Input](#input) · [Collision and navigation](#collision-and-navigation) · [2D drawing](#2d-drawing) ·
[Fonts & text](#fonts--text) · [Camera2D](#camera2d) · [Audio](#audio) ·
[Timing](#timing) · [Particles](#particles) · [3D](#3d) · [Images](#images) · [Math](#math)

---

## Core

`nc_open_window_ex(w, h, title, flags)` accepts a bitwise OR of
`NC_FLAG_FIXED_SIZE`, `NC_FLAG_BORDERLESS`, `NC_FLAG_FULLSCREEN`,
`NC_FLAG_VSYNC` and `NC_FLAG_MSAA_4X`. Zero gives the usual resizable
window. MSAA is a request and the context may provide fewer samples.

On desktop, `nc_set_window_resizable(on)` and
`nc_set_window_borderless(on)` adjust window attributes. Use
`nc_set_window_fullscreen(!nc_is_window_fullscreen(), 0)` to toggle
the primary monitor at its current refresh rate. Leaving fullscreen
restores the windowed size and, where supported, position.
`nc_get_monitor_count()` and `nc_get_monitor_info(index)` report the
current displays, pixel dimensions, refresh rate and UI scale.
The browser manages its own window and returns no desktop monitors.
`nc_set_window_icon(image)` copies RGBA pixels on Windows and X11.
`nc_set_adaptive_vsync()` falls back to regular vsync and returns false
when the driver lacks swap control tear support.

Window coordinates are logical units. Use `nc_get_framebuffer_width()`
and `nc_get_framebuffer_height()` for physical pixels and
`nc_get_window_scale()` for UI scale. Example 02 draws into a render
texture and uses the same dimensions for presentation and input.

```c
NcRect dst = nc_get_letterbox_rect(320, 180, true);
nc_draw_texture_pro(canvas.texture, (NcRect){0}, dst, (NcVec2){0}, 0, NC_WHITE);
NcVec2 p = nc_window_to_virtual(nc_get_mouse_position(), 320, 180, true);
```

The last argument requests integer enlargement. Smaller windows still
fit the whole canvas. Pointer positions over the bars stay outside
the virtual bounds so callers can ignore them.

| Function | Purpose |
|---|---|
| `nc_open_window(w, h, title)` | open window + OpenGL context |
| `nc_close_window()` | close and release everything |
| `nc_window_should_close()` | true when the user closes the window |
| `nc_set_window_should_close(b)` | end the main loop programmatically |
| `nc_set_window_title(t)` / `..._size(w,h)` / `..._position(x,y)` | window properties |
| `nc_get_window_width()` / `nc_get_window_height()` | current size |
| `nc_set_vsync(on)` | match the monitor refresh |
| `nc_begin_drawing()` | start a frame (polls input) |
| `nc_end_drawing()` | show the frame, wait for target FPS |
| `nc_clear(color)` | fill the drawing surface |
| `nc_set_target_fps(fps)` | frame pacing target (0 = unlimited, default 60) |
| `nc_get_fps()` | measured frames per second |
| `nc_get_frame_time()` | seconds the last frame took |
| `nc_get_time()` | seconds since the window opened |
| `nc_log(level, fmt, ...)` / `nc_set_log_level(l)` | logging |

```c
nc_open_window(800, 450, "My game");
nc_set_target_fps(60);
while (!nc_window_should_close())
{
    nc_begin_drawing();
    nc_clear(NC_NOCTURNE);
    /* draw the frame */
    nc_end_drawing();
}
nc_close_window();
```

## Native hosts

The [build instructions](../README.md#direct-linux-display) cover Android,
iOS and Linux DRM/KMS. The default application is
[example 19](../examples/19_touch.c). Mobile hosts call your
`int main(void)` on the game thread. Keep the standard
`while (!nc_window_should_close())` loop. That call pumps native events
and waits when the application is suspended. The operating system or
display mode owns the window dimensions. Query them each frame.

```c
static void lifecycle(bool paused, void *user)
{
    bool *save_requested = user;
    if (paused)
        *save_requested = true;
}

// After opening the window
bool save_requested = false;
nc_set_lifecycle_callback(lifecycle, &save_requested);

// Inside a frame
for (int i = 0; i < nc_get_touch_count(); ++i)
{
    NcTouch touch;
    if (nc_get_touch(i, &touch))
        nc_draw_circle(touch.position.x, touch.position.y, 24, NC_ORANGE);
}
```

- A touch ID follows the contact until release. Indices can move when
  another finger lifts. The engine tracks up to `NC_MAX_TOUCHES` (16).
  Positions use window coordinates with the origin at top left. An
  invalid index or null destination returns false.
- The first active touch also drives the mouse position and left button.
  Desktop mouse events do not synthesize touch contacts.
- The optional callback runs on the game thread. Keep it short and
  avoid drawing while suspended. Clear it with
  `nc_set_lifecycle_callback(NULL, NULL)` before releasing its user data.
  The host stops audio during suspension and resets frame timing on resume.
- Android keeps its EGL context while replacing a lost window surface.
  It uses the activity's internal data directory for relative file access.
  The APK helper packages the native library and manifest. Game assets
  must be supplied separately or embedded in the game.
- UIKit delivers input to the game thread and tracks logical points
  separately from drawable pixels. The EAGL path uses its own screen
  framebuffer. Returning from a render texture rebinds that framebuffer.
  The native Metal renderer presents directly to a CAMetalLayer.
  The optional ANGLE build uses a Metal layer and requires an iOS ANGLE
  distribution matching the target architecture. The EAGL window uses
  single-sample rendering. Multisampled offscreen targets remain available.
- KMS drives one connector and uses page flips for presentation. The
  evdev path supports basic keyboard controls, relative pointer motion,
  the primary button and vertical scrolling. SIGINT and SIGTERM ask
  the loop to exit so `nc_close_window()` can restore the display.

## Input

Keyboard: `nc_key_down/up/pressed/released(NC_KEY_...)`. `pressed` and
`released` are edges computed against the previous frame.

Mouse: `nc_get_mouse_x/y()`, `nc_get_mouse_position()`,
`nc_set_mouse_position(x, y)`, `nc_show_cursor(b)`,
`nc_get_mouse_wheel()` / `nc_get_mouse_wheel_x()`,
`nc_mouse_button_down/pressed/released/up(NC_MOUSE_BUTTON_...)`.

Gamepads (0..15): `nc_gamepad_connected(i)`, `nc_gamepad_name(i)`,
`nc_gamepad_button_down/pressed/released(i, NC_PAD_BUTTON_...)`,
`nc_gamepad_axis(i, NC_PAD_AXIS_...)` (sticks -1..1 with a deadzone via
`nc_set_gamepad_deadzone(dz)`, triggers 0..1), and
`nc_set_gamepad_connect_callback(cb)` for plug/unplug events.

```c
if (nc_key_pressed(NC_KEY_SPACE)) fire();
float move = nc_gamepad_axis(0, NC_PAD_AXIS_LEFT_X);
```

### Actions and gestures

Bind once after opening the window. Read the result after `nc_begin_drawing()`
on each frame. [Example 39](../examples/39_input.c) combines keyboard,
controller and touch, then replays the same inputs.

```c
nc_bind_action("jump", (NcBinding){NC_BIND_KEY, NC_KEY_SPACE, 0});
nc_bind_action("jump", (NcBinding){NC_BIND_BUTTON, NC_PAD_BUTTON_A, -1});
nc_bind_action("jump", (NcBinding){NC_BIND_GESTURE, NC_GESTURE_TAP, 0});
nc_bind_action("move", (NcBinding){NC_BIND_AXIS, NC_PAD_AXIS_LEFT_X, 0});

// Inside the frame
if (nc_action_pressed("jump")) jump();
float velocity = 200.0f * nc_action_value("move");
```

The strongest magnitude wins. Switching between held bindings keeps the
action down without another press. The threshold is 0.5. Use
`NC_BIND_AXIS_POSITIVE` or `NC_BIND_AXIS_NEGATIVE` for one direction,
`NC_BIND_MOUSE` for a mouse button and gamepad index -1 for any pad.
There are 64 actions with up to eight bindings each. Names accept up to
63 UTF-8 bytes without whitespace. Inspect bindings with
`nc_action_binding(name, index, &binding)`. To rebind, call
`nc_unbind_action(name)` and add the replacement bindings.
`nc_save_actions(path)` writes a versioned text file. A failed
`nc_load_actions(path)` leaves the active map intact.

Use `nc_get_touch_count()` and `nc_get_touch(i, &touch)` on mobile,
Windows and X11 with XInput 2.2. Follow `touch.id` across frames.
The first contact drives the left mouse button. The left mouse button
also works for one-finger gestures without a touchscreen.

`nc_gesture(kind)` reports taps and swipes on release. A tap lasts at
most 300 ms with less than 8 pixels of travel. Drag begins at 8 pixels.
A swipe covers at least 40 pixels within 500 ms. For two contacts,
`nc_get_gestures()` reports their midpoint, change in separation in
logical pixels and clockwise rotation in radians since the last frame.

### Desktop text, files and cursor

`nc_text_input()` returns up to 511 bytes of committed UTF-8 for this
frame, including IME commits delivered by the window backend. Use key
queries for editing commands. `nc_ime_preedit()` exposes ongoing Win32
composition and returns an empty string on other main-window backends.
Read or write UTF-8 with `nc_get_clipboard_text()` and
`nc_set_clipboard_text(text)`. Copy clipboard data before changing it.
Read up to 16 dropped paths with `nc_dropped_file_count()` and
`nc_dropped_file(i)`. Copy paths and text before the next frame.

Use `nc_capture_mouse(true, nc_raw_mouse_supported())` for camera control,
read `nc_get_mouse_delta()` each frame and release with
`nc_capture_mouse(false, false)`. Capture restores the chosen visibility
on release. `nc_set_custom_cursor(image, hot_x, hot_y)` copies RGBA pixels.
Pass `(NcImage){0}, 0, 0` to restore the default cursor.

### Recording and replay

Allocate an array such as `static NcInputFrame tape[300]`. Start with
`nc_record_input(tape, 300)`. Call `nc_stop_input()` to finish early or
let the buffer fill. Save `nc_input_frame_count()` before starting
`nc_replay_input(tape, count)`. Keep the array alive until the operation
ends. Each call to `nc_begin_drawing()` consumes one frame. Check
`nc_input_replaying()` **before** that call to identify the final playback
frame. Its snapshot remains readable after automatic stop.

Playback starts with released buttons and applies the current action map.
It restores keys, pointer, wheel, touches, committed text, controller
buttons and axes, and gesture timing. Window events and tools stay live.
File drops, clipboard contents, device feedback and game time are outside
the recording. Use a fixed simulation step for repeatable gameplay.

### Controllers and optional tool windows

The default desktop build uses GLFW's bundled controller mappings.
Pass SDL-style database text to `nc_update_gamepad_mappings(text)`.
`nc_gamepad_count()` counts connected pads. Their indices can have gaps.
Use `nc_player_gamepad(player)` for a stable assignment until disconnect,
or `nc_assign_gamepad(player, index)` to move a pad. Use -1 to clear a slot.

With SDL 3.2 or newer installed, build with `make SDL3=1 linux` or
`cmake -S . -B build/sdl3 -DNOCTURNE_SDL3=ON` followed by
`cmake --build build/sdl3`. This enables the SDL controller driver and
secondary windows. `nc_gamepad_rumble(i, low, high, ms)` accepts strengths
from 0 to 1. `nc_gamepad_gyro(i, &rate)` reports radians per second.
Unsupported operations return false and unknown battery levels return
-1 from `nc_gamepad_battery(i)`.

Open a tool with `nc_open_tool_window(320, 200, "Inspector")` after opening
the main window. An ID of zero indicates failure or missing SDL support.
On the main thread, read `nc_tool_input(tool, &state)` after the main
input poll for size, focus, pointer, text and IME composition. Present
an RGBA image with `nc_present_tool_window(tool, image)`. The image scales
to the tool surface and remains yours to unload. When
`state.close_requested` is set, call `nc_close_tool_window(tool)`.
Closing the main window releases all remaining tools.

## Collision and navigation

These queries run without a window. [Example 40](../examples/40_navigation.c)
compares a straight swept move with an A* route. Left-click to edit walls,
right-click to set the destination and press Space to toggle diagonals.

### Overlap, rays and sweeps

Touching counts as overlap. Use nonnegative radii and rectangle sizes and
ordered box bounds. `nc_point_in_rect`, `nc_point_in_circle`,
`nc_point_in_triangle` and `nc_point_in_capsule2d` test a 2D point.
Use `nc_rects_overlap`, `nc_circles_overlap`, `nc_circle_vs_rect` and
`nc_circle_vs_triangle` for larger shapes. In 3D use `nc_point_in_box`,
`nc_point_in_sphere`, `nc_boxes_overlap`, `nc_spheres_overlap`,
`nc_sphere_vs_box`, `nc_sphere_vs_capsule`, `nc_capsules_overlap` and
`nc_sphere_vs_triangle`. A capsule is a segment plus a radius. A zero
length segment gives a sphere.

Ray queries take an origin, direction, shape and maximum distance.
Use a unit direction for `nc_ray_vs_aabb`. The rectangle, circle, sphere,
triangle and mesh routines normalize directions internally. Read
`NcRayHit.hit` before using the distance, point or normal.

```c
NcRect player = {0, 0, 16, 16}, wall = {80, 0, 4, 64};
NcVec2 delta = {100, 0};
NcRayHit hit = nc_sweep_rect(player, delta, wall);
player.x += hit.hit ? hit.distance : delta.x;  // stops at x = 64
```

`nc_sweep_rect`, `nc_sweep_box`, `nc_sweep_circle` and `nc_sweep_sphere`
move one shape against a stationary shape of the same kind. The delta
sets direction and maximum travel. The hit point is the moving center,
with z zero in 2D. Starting in contact returns distance zero and a zero
normal. Handle separation before applying sliding or bounce.

### Picking and spatial indexes

Use the same viewport dimensions and camera as the draw call. Keep CPU
vertices and indices for picking. Meshes uploaded to the GPU alone do
not retain those arrays.

```c
NcVec3 origin, direction;
if (nc_pick_ray(camera, nc_get_mouse_position(), nc_get_window_width(),
                nc_get_window_height(), &origin, &direction))
{
    int triangle;
    NcRayHit hit = nc_ray_vs_mesh(origin, direction, 1000, vertices, vertex_count,
                                  indices, index_count, transform, &triangle);
    if (hit.hit)
        nc_draw_text(12, 12, NC_WHITE, "Triangle %d", triangle);
}
```

The mesh query tests both windings and returns the nearest world-space
hit. For many objects, first query an index of world-space boxes built
with `nc_transform_bounds`.

```c
NcSpatialIndex *index = nc_build_spatial_index(NC_SPATIAL_BVH, boxes, count, 0);
int ids[32];
int hits = nc_query_spatial_ray(index, origin, direction, 1000, ids, 32);
for (int i = 0; i < hits && i < 32; ++i)
    inspect_object(ids[i]);
nc_free_spatial_index(index);
```

The index copies boxes and returns original array indices in traversal
order. Rebuild after moving objects. Pass a positive cell size for
`NC_SPATIAL_GRID`. Both the grid and `NC_SPATIAL_QUADTREE` partition XY
and check Z on each box. `NC_SPATIAL_BVH` splits along the longest 3D
axis. Use `nc_query_spatial(index, region, ids, capacity)` for region
overlap. Both queries return the total number of matches even when the
output is short. Use NULL and capacity zero to count.

### Paths

```c
unsigned char blocked[9] = {0,1,0, 0,1,0, 0,0,0};
int route[9];
int length = nc_grid_path(blocked, 3, 3, 0, 2, true, route, 9);
```

Cell IDs are `y * width + x`. Nonzero cells block travel. Diagonals cost
the square root of two and require both adjacent orthogonal cells to be
free. The route includes start and goal. Zero means no path or invalid
input. A short buffer is unchanged and the return value gives the required
number of entries.

For custom graphs, `nc_astar` asks the neighbor callback for successive
edges from each node. Set the nonnegative edge cost and return the next
node ID, or -1 to end enumeration. Use a fixed nonnegative heuristic that
never overestimates remaining cost, or NULL for Dijkstra's algorithm.
`nc_navmesh_path` accepts prebuilt walkable triangles and their neighbor
indices. Use -1 on boundaries. It returns a corridor of triangle IDs
based on centroid distances. Mesh generation and waypoint smoothing are
left to the game.

### Optional 2D physics

Run `make physics` and link `-lnocturne_physics -lnocturne` in that order,
or configure CMake with `-DNOCTURNE_PHYSICS=ON` and link
`Nocturne::nocturne_physics`. The default library excludes the solver.
Run `make check-physics` for its headless tests.

```c
NcPhysics2D settings = {{0, 980}, 0.6f, 0.3f, 4};
NcBody2D ball = {.position = {120, 40}, .radius = 12, .inverse_mass = 1};
NcRect floor_rect = {0, 400, 800, 20};
// Call once per fixed simulation tick, retaining ball between ticks.
nc_step_physics2d(settings, &ball, 1, &floor_rect, 1, 1.0f / 60);
```

The solver integrates solid disks, resolves disk pairs and stationary
rectangles, and applies bounce and friction including angular velocity.
Set inverse mass to zero to fix a disk. Angles use radians. The caller
owns the arrays. Pair checks are quadratic and contacts are discrete.
Choose 1–128 substeps so the fastest disk travels less than its radius
per substep, or use explicit sweeps for fast projectiles.

## 2D drawing

For a stencil mask, call `nc_clear_stencil()` on the window and check
its return value. Use `nc_set_stencil_mode(NC_STENCIL_WRITE, 1)` to
draw a shape and mark its pixels. Select `NC_STENCIL_EQUAL` or
`NC_STENCIL_NOT_EQUAL` with the same reference for subsequent draws.
`NC_STENCIL_OFF` disables the mask. Starting a frame or entering texture
mode also disables it. Render textures have no stencil attachment.

Use `nc_set_blend_mode` with `NC_BLEND_ALPHA` (the frame default),
`NC_BLEND_ADD`, `NC_BLEND_MULTIPLY`, `NC_BLEND_NONE`,
`NC_BLEND_PREMULTIPLIED` (supply RGB already scaled by alpha), or
`NC_BLEND_SUBTRACT` (destination minus source times source alpha).
For custom equations, `nc_set_blend_custom(NC_FACTOR_ONE, NC_FACTOR_ONE,
NC_EQUATION_ADD)` adds both colors without alpha weighting. See example 03.

Clipping: `nc_begin_scissor(x, y, w, h)` ... `nc_end_scissor()`
(auto-ended at `nc_end_drawing`).

Shapes (all batched, one draw call per flush):

| Function | Shape |
|---|---|
| `nc_draw_pixel(x, y, color)` | single pixel |
| `nc_draw_line(x1, y1, x2, y2, thickness, color)` | thick line |
| `nc_draw_rectangle(x, y, w, h, color)` | filled rectangle |
| `nc_draw_rectangle_lines(x, y, w, h, thickness, color)` | outlined rectangle |
| `nc_draw_circle(cx, cy, r, color)` | filled circle |
| `nc_draw_circle_lines(cx, cy, r, thickness, color)` | outlined circle |
| `nc_draw_ellipse(cx, cy, rx, ry, color)` | filled ellipse |
| `nc_draw_ring(cx, cy, inner, outer, a0, a1, segments, color)` | ring / pie slice (degrees) |
| `nc_draw_triangle(a, b, c, color)` | filled triangle |
| `nc_draw_triangle_lines(a, b, c, thickness, color)` | outlined triangle |
| `nc_draw_polygon(cx, cy, sides, radius, rotation, color)` | regular n-gon |

Textures:

| Function | Purpose |
|---|---|
| `nc_draw_texture(tex, x, y, tint)` | whole texture at (x, y) |
| `nc_draw_texture_rec(tex, src, x, y, tint)` | sub-rectangle of the texture |
| `nc_draw_texture_pro(tex, src, dest, pivot, rot, tint)` | full control; negative dest size flips |

Sprites (`NcSprite` = texture + source rect + pivot):

```c
NcSprite s = nc_load_sprite("ship.png");      // pivot = center
nc_draw_sprite(s, x, y, rotation_deg, scale, NC_WHITE);
```

### Atlases and animation

```c
NcAtlas sheet = nc_make_sprite_sheet(texture, 32, 32);
NcAnimation walk = nc_make_animation(sheet, 0, 6, 12, NC_PLAY_LOOP);
// Each frame
nc_update_animation(&walk, dt);
nc_draw_sprite_ex(nc_get_animation_sprite(walk), position,
                  nc_vec2(facing_left ? -1 : 1, 1), 0, NC_WHITE);
```

A grid uses complete cells in row-major order with centered pivots.
For custom rectangles pass an array of `NcAtlasFrame` to
`nc_make_atlas(texture, frames, count)`. Keep the texture, frames and
names alive for all animations. `nc_find_atlas_frame` returns the first
matching index or -1. Positive frame durations override the default FPS.
The optional `on_frame(frame, event, user)` callback runs when playback
enters a frame with a nonzero event. Construction and restart are silent.
Use `NC_PLAY_ONCE` to hold the final frame, `NC_PLAY_LOOP` to wrap or
`NC_PLAY_PING_PONG` to reverse at each end. Set `paused` to freeze and
call `nc_restart_animation` to return to the first frame.

### Panels and paths

- `nc_draw_texture_tiled(texture, source, dest, tile_size, tint)` repeats a
  subrectangle without changing texture wrapping. The last row and column
  are cropped to fit. A zero source uses the whole image. The limit is
  1,048,576 tiles per call.
- `nc_draw_nine_patch(texture, patch, dest, tint)` stretches the center and
  edges. Specify source and left, top, right and bottom borders in pixels.
  Borders shrink proportionally if the destination is too small.
- `nc_draw_rounded_rectangle` clamps the radius to half the shortest side.
  `nc_draw_rectangle_gradient` takes four corner colors clockwise from top left.
- `nc_draw_bezier` takes two endpoints with two control points between them.
  `nc_draw_spline` follows a list of points. Both take thickness and color.
- `nc_draw_textured_polygon` takes a convex perimeter and one normalized
  UV pair per vertex, followed by the vertex count and tint.

## Fonts & text

| Function | Purpose |
|---|---|
| `nc_load_font(path, size)` | bake a TTF/OTF, ASCII set |
| `nc_load_font_ex(path, size, codepoints, n)` | bake any codepoint list |
| `nc_load_font_default()` | built-in 16 px font (shared) |
| `nc_draw_text(x, y, color, fmt, ...)` | printf-style text, default font |
| `nc_draw_text_ex(font, x, y, size, spacing, color, fmt, ...)` | any font, scaled, spaced |
| `nc_measure_text(text, size)` | width in pixels (default font) |
| `nc_measure_text_ex(font, text, size, spacing)` | `NcVec2` width/height |
| `nc_unload_font(font)` | free (the default font is shared) |

## Camera2D

```c
NcCamera2D cam = { .target = { px, py }, .offset = { w/2, h/2 },
                   .rotation = 0, .zoom = 1 };
nc_begin_mode2d(cam);
nc_draw_rectangle(px - 20, py - 20, 40, 40, NC_LIME); // world coords
nc_end_mode2d();

NcVec2 mouse_world = nc_screen_to_world2d(cam, nc_get_mouse_position());
```

Zoom > 1 enlarges the world; rotation is degrees clockwise.

Use `nc_world_to_screen2d` for the reverse conversion. Each clipped view
uses local coordinates. For the right view below, subtract 400 from mouse X
before calling `nc_screen_to_world2d`. Views use the scissor and camera
state and cannot be nested.

```c
nc_camera2d_follow(&camera, player, 0.12f, dt);
nc_camera2d_constrain(&camera, level_bounds, nc_vec2(400, 450));
NcCamera2D view = camera;
view.offset = nc_vec2_add(view.offset, nc_update_camera_shake(&shake, dt));
nc_begin_view2d(view, 400, 0, 400, 450);
// Draw the world here.
nc_end_view2d();
```

Follow takes a half-life in seconds. Zero snaps to the target. Bounds account
for zoom, rotation and offset, centering any axis where the level cannot
fill the view. Start a shake with `shake = nc_make_camera_shake(12, 0.45f, 37)`
for a 12-pixel amplitude, 0.45-second duration and seed 37. Apply the offset
to a temporary camera to avoid drift.

## Timing

Advance each clock once per frame with elapsed seconds. No window is required.

```c
NcTimer pulse = nc_make_timer(0.5, true);
NcTween slide = nc_make_tween(-120, 20, 0.35, NC_EASE_CUBIC_OUT);
// Each frame
int ticks = nc_update_timer(&pulse, dt);
float x = nc_update_tween(&slide, dt);
```

Repeating timers keep fractional time and return elapsed ticks up to
`INT_MAX`. A one-shot timer reports completion once. Set `paused` on a
timer or on `slide.timer` to freeze it. `nc_restart_timer` clears elapsed
time and resumes. Nonpositive tween durations immediately select the end
value. `nc_ease(curve, progress)` clamps input to [0, 1]. Back-out easing
can overshoot the end value.

For a sequence, pass a persistent array of `NcSequenceStep` and a user
pointer to `nc_make_sequence`. Each step animates a borrowed float from
start to end, or waits if its value pointer is NULL. Zero-duration steps
complete immediately on update. An optional completion callback receives
the user pointer. `nc_update_sequence(&sequence, dt)` carries excess time
into subsequent steps and returns true on completing the last step.
Call `nc_restart_sequence` to replay. Example 18 combines a sequence,
a repeating timer and an animation event that starts a tween.

## Audio

```c
NcSound boom = nc_load_sound("boom.wav"); // WAV/MP3/FLAC/OGG
nc_set_sound_volume(boom, 0.8f);
nc_play_sound(boom);                      // overlapping plays are fine

NcMusic track = nc_load_music("theme.ogg"); // streamed from disk
nc_set_music_looping(track, true);
nc_play_music(track);
float pos = nc_get_music_time_played(track);
```

Sounds: `nc_load_sound`, `nc_load_sound_from_pcm(samples, frames,
channels, rate)`, `nc_play/nc_stop_sound`, `nc_set_sound_volume/pitch/pan`.
Music: `nc_play/stop/pause/resume_music`, `nc_seek_music(m, seconds)`,
`nc_music_is_playing`, `nc_get_music_time_played/length`,
`nc_set_music_volume/pitch/pan/looping`.
The audio device is opened lazily; `nc_init_audio()` and
`nc_close_audio()` control it explicitly. Without an audio device the
engine runs silently (null backend).

### Formats, loops and crossfades

WAV, MP3, FLAC and Ogg Vorbis are built in. Native builds also recognize
`.xm` and `.mod` via **libopenmpt** and `.opus` via **libopusfile**. These
shared libraries are loaded only when needed. On Debian install the runtime
packages providing `libopenmpt.so.0` and `libopusfile.so.0`; on macOS use
`libopenmpt.0.dylib` and `libopusfile.0.dylib`; on Windows place
`libopenmpt.dll` and `libopusfile-0.dll` and their dependencies beside the
executable. Missing codecs, including on the web, return a null handle.
Optional formats decode up front to 48 kHz stereo PCM (256 MiB limit).

```c
// Play the first two seconds once, then repeat [2, 10) without polling.
NcMusic exploration = nc_load_music_loop("forest.ogg", 2.0, 10.0);
NcMusic battle = nc_load_music("battle.flac");
nc_play_music(exploration);
// Later, start battle from zero and stop exploration after 1.5 seconds.
nc_crossfade_music(exploration, battle, 1.5f);
```

Custom loops decode the whole file to memory, even for built-in formats.
Points are rounded to source frames; choose matching waveform boundaries
for a click-free loop. `nc_set_music_looping(track, false)` disables the
loop. For long tracks without custom points use `nc_load_music` to stream
built-in formats. Crossfades require distinct tracks, a playing source and
0 < duration <= 3600 seconds. Both handles remain owned by the caller.

### Spatial audio and voice limits

```c
// Update once per frame. Positions are metres, velocities metres/second.
nc_set_audio_listener(camera, camera_velocity);
NcAudioSource source = {.position = car_position, .velocity = car_velocity,
    .min_distance = 1, .max_distance = 100, .rolloff = 1, .doppler = 1};
nc_set_sound_3d(motor, &source);
```

Use a mono source for directional effects. Inverse-distance attenuation is
clamped at `min_distance` and `max_distance`; set `doppler` to zero to
disable the velocity effect. Pass NULL to restore non-spatial playback.
All voices of a sound share its spatial settings. Each sound pools eight
voices. `nc_set_sound_voice_limit(sound, n)` limits this to 1..8 and stops
current copies if the limit changes. `nc_play_sound_priority(sound, p)`
uses an idle voice or replaces the lowest priority, oldest first on ties.
It returns false if all active voices outrank `p`. Ordinary plays use 0.

### Devices, procedural streams and recording

```c
NcAudioDevice outputs[8];
int count = nc_audio_devices(false, outputs, 8); // true lists inputs
NcAudioConfig config = {.playback = count ? outputs[0].name : NULL,
                        .sample_rate = 48000, .period_frames = 256};
if (!nc_init_audio_ex(config)) nc_init_audio(); // retry system default
```

Call before loading audio. Zero selects the backend default for rate
(8000..192000 Hz) or period (up to 8192 frames). Smaller periods request
lower latency; hardware buffering can add latency. `nc_audio_sample_rate()`
returns the mixer rate. Names are copied; the first matching name wins.
Explicit selection fails rather than silently switching devices. Poll
`nc_audio_devices_changed()` occasionally on the control thread, not in an
audio callback. It compares device lists and consumes stop/reroute events.
Backends may reroute automatically. To switch manually, close audio, reopen
with the new name and reload handles; closing invalidates all handles.

With audio open, `nc_open_audio_stream(bus, generate, user)` starts a
procedural source. Its callback receives zeroed interleaved stereo floats:

```c
static void synth(float *pcm, unsigned frames, unsigned rate, void *user)
{
    double *phase = user;
    for (unsigned i = 0; i < frames; ++i) {
        pcm[2*i] = pcm[2*i+1] = (float)(0.1 * sin(*phase));
        *phase += 6.28318530718 * 440.0 / rate;
        if (*phase >= 6.28318530718) *phase -= 6.28318530718;
    }
}
```

`nc_start_recording(name, rate, capture, user)` opens one microphone
(NULL for default, 0 for native rate). The capture callback receives
`const float *mono, unsigned frames, unsigned rate, void *user`. Request
platform permission first. A failed open returns false. Use a preallocated
queue for samples you want to save; don't write files, allocate, block or
call Nocturne on either callback thread. Keep user data alive until
`nc_close_audio_stream(stream)` or `nc_stop_recording()` returns. Closing
audio stops both kinds of callback.

### Mixer buses

Sounds and music play through one of three stereo mixer buses, so a whole
category shares one volume, mute or effect. Loaded sounds start on
`NC_BUS_SFX` and music streams start on `NC_BUS_MUSIC`; `nc_route_sound` and
`nc_route_music` move a handle to another bus at any time.

```c
nc_set_bus(NC_BUS_MUSIC, (NcBusSettings){.volume = 0.5f});
nc_set_bus(NC_BUS_VOICE, (NcBusSettings){.mute = true});
nc_set_bus(NC_BUS_SFX, (NcBusSettings){
    .volume = 1.0f, .filter = NC_BUS_FILTER_LOWPASS,
    .cutoff = 1200.0f, .q = 0.707f});
nc_route_sound(dialogue, NC_BUS_VOICE);
float sfx_level = nc_bus_peak(NC_BUS_SFX); // peak since the previous call
```

Bus settings: `volume` (0..4), `mute`, an optional built-in `filter`, and an
optional `processor` callback with its `user` pointer. The pipeline on the
audio thread is: mixed voices, filter, pitch shift, distortion, delay,
reverb, user processor, volume and mute. All new effects default to off:

- `pitch_semitones` (-12..12) shifts pitch without changing tempo using
  two overlapping 50 ms delay windows. This adds latency when enabled.
- `distortion` (0..1) drives a soft clipper.
- `delay_seconds` (0..1) and `delay_mix` (0..1) must both be nonzero for
  echo. `delay_feedback` (0..0.95) sets the repeat level.
- `reverb` (0..1) mixes in four staggered feedback reflections.

`filter` is a second-order `NC_BUS_FILTER_LOWPASS` or
`NC_BUS_FILTER_HIGHPASS` with `cutoff` in 20..20000 Hz and `q` in 0.1..10
(0.707 is Butterworth/flat); cutoff is clamped below the engine's Nyquist
limit, and `NC_BUS_FILTER_NONE` disables the filter and ignores both values.
The filters reuse miniaudio's biquads and can be changed live: changing only
cutoff or q reinitializes coefficients while keeping the filter state. The
processor callback runs with interleaved stereo floats (modified in place);
it must not allocate, block or call Nocturne. The settings struct itself is
copied by `nc_set_bus`, but the callback and `user` pointer must stay valid
while audio runs: replacing a processor does not wait for an in-flight call,
so keep old user data alive until after `nc_close_audio()`. `nc_bus_peak`
returns the peak absolute output after volume and mute and resets it, so
meters are cheap; it returns 0 for an invalid bus or before initialization.
`nc_set_bus` returns false for an invalid bus or filter, a volume outside
0..4, an enabled filter's cutoff outside 20..20000 Hz or q outside 0.1..10,
any non-finite value, or before the audio engine is initialized; the bus
keeps its previous settings. `nc_route_sound` / `nc_route_music` return false
for invalid or unloaded handles.

Example [38 Mixer](../examples/38_mixer.c) routes a blip, a looping music
pad and a voice-like sound to the three buses, applies a live low/high-pass
filter and a soft-clip processor to SFX, and meters them live. Toggle echo
and reverb with E and shift the moving voice up a fifth with P.

## Particles

Use one `NcParticleEmitter` per effect. It borrows the storage array and
copies the settings. Keep the array alive and give each emitter its own
array. Creating, updating and emitting particles need no graphics context.

```c
NcParticle pool[256];
NcParticleSettings settings = {0};
settings.velocity = nc_vec3(0, -80, 0);
settings.spread = nc_vec3(40, 20, 0);
settings.acceleration = nc_vec3(0, 100, 0);
settings.rate = 60;
settings.lifetime = 1.5f;
settings.start_size = 24;
settings.tint = NC_WHITE;
NcParticleEmitter smoke = nc_make_particle_emitter(pool, 256, settings, 42);
smoke.position = nc_vec3(400, 300, 0);
nc_emit_particles(&smoke, 16);

// Each frame, before drawing
nc_update_particles(&smoke, nc_get_frame_time());
// Between nc_begin_drawing and nc_end_drawing
nc_draw_particles_2d(&smoke, texture);
```

The last constructor argument seeds the emitter's own random sequence.
New particles start at `position` with velocity varied independently by
up to `spread` on each axis. Moving the emitter leaves existing particles
in place. Set `settings.rate` to zero to stop continuous emission.
`nc_emit_particles` returns the number of particles added immediately.
Excess births are dropped when the pool fills. Lifetime is in seconds.
Size interpolates from `start_size` to `end_size` over that lifetime.

The 2D path uses XY coordinates and square sprites in pixels. For 3D,
call `nc_draw_particles_3d(&emitter, texture)` inside a 3D block with sizes
in world units. Both paths use the full texture and preserve spawn order.
For glowing particles, draw opaque geometry first, disable depth writes
and use additive blending as shown in example 17.

### Particle presets

Example 17 saves `fountain.ncp` in the working directory with S and
reloads it with L. `nc_save_particle_settings(path, settings)` overwrites
the named file. `nc_load_particle_settings(path, &settings)` leaves the
destination unchanged on failure. Both return a success flag. Only the
effect settings are stored. Position, random state and live particles
belong to the emitter.

```ini
# All eight fields are required, in any order.
velocity = 0 7 0
spread = 1.5 1 1.5
acceleration = 0 -9 0
rate = 320
lifetime = 1.35
start_size = 0.26
end_size = 0
tint = 60 170 255 195
```

Use finite numbers, nonnegative spread, rate and sizes, positive lifetime
and four integer RGBA channels from 0 to 255. Lines can contain up to 511
bytes before the newline. Unknown or duplicate keys are rejected.

## 3D

Consecutive filled draws with the same mesh, texture, tint, lighting and
sidedness share a draw call on instancing-capable contexts. This includes
primitives, billboards and decals. Each batch holds up to 256 transforms.
The renderer preserves submission order and flushes before incompatible
draws, state changes, readback and the end of the 3D block. Read render
statistics after `nc_end_mode3d()` to include the final batch. Skinned
meshes and wireframe drawing use individual submissions.

Inside a 3D block, `nc_set_depth_test(on)` controls visibility against
stored depths and `nc_set_depth_write(on)` controls depth updates.
`nc_set_cull_mode` accepts `NC_CULL_NONE`, `NC_CULL_FRONT` or
`NC_CULL_BACK`. `nc_set_wireframe(true)` draws triangle outlines with
one line loop per face for debugging. These settings reset at the end of
the block. Example 12 demonstrates them.

`nc_draw_mesh_instanced(mesh, texture, transforms, count, tint)` takes an
array of `NcMat4` transforms. A zero texture draws white before tinting.
`nc_is_instancing_supported()` reports whether a filled mesh can draw
all copies in one call. Older contexts and wireframe mode draw each copy
separately. Example 11 draws a ring of 32 posts this way.

For a skybox, supply six square RGBA images of the same size to
`nc_load_cubemap(faces)` in +X, −X, +Y, −Y, +Z, −Z order. The CPU
images can be freed after upload. Call `nc_draw_skybox(sky, camera)`
after clearing and before `nc_begin_mode3d` with a perspective camera.
Custom shaders can use `nc_set_shader_cubemap(shader, location, sky)`
to bind a samplerCube on unit 1. Release with `nc_unload_cubemap(sky)`.

```c
NcCamera3D cam = { .position = { 6, 5, 8 }, .target = { 0, 0, 0 },
                   .up = { 0, 1, 0 }, .fov_y = 55, .projection = NC_CAMERA_PERSPECTIVE };
nc_begin_mode3d(cam);
nc_draw_grid(20, 1.0f);
nc_draw_cube((NcVec3){ 0, 1, 0 }, (NcVec3){ 2, 2, 2 }, NC_MAROON);
nc_draw_sphere((NcVec3){ 2, 1, 0 }, 1.0f, NC_LIME);
nc_end_mode3d();
/* 2D drawing (HUD) resumes here */
```

Primitives: `nc_draw_cube(center, size, color)`, `nc_draw_sphere(center,
radius, color)`, `nc_draw_cylinder(center, radius, height, color)`,
`nc_draw_plane(center, size, color)` (ground plane),
`nc_draw_line3d(a, b, thickness, color)`, `nc_draw_grid(slices, spacing)`.

Meshes: `nc_gen_mesh_cube/sphere/plane/cylinder(...)`,
`nc_load_mesh_from_obj(path)`, `nc_unload_mesh(mesh)`.

**Indexed meshes.** `nc_upload_mesh(vertices, count, indices, index_count)`
uploads interleaved `NcVertex3D` data (position, normal, UV, tint) and
returns a handle with local bounds computed. `nc_update_mesh_vertices`
replaces the same-size vertex array and recomputes bounds;
`nc_generate_normals` and `nc_generate_tangents` build smooth surface
frames on the CPU (both also work before a window is open). Query with
`nc_mesh.bounds`, or transform it with `nc_transform_bounds(bounds, mat)`
and test visibility against a camera with
`nc_bounds_in_frustum(bounds, view_projection)`.

```c
NcVertex3D v[4] = ...; unsigned int idx[6] = {0,1,2, 0,2,3};
nc_generate_normals(v, 4, idx, 6);
NcMesh mesh = nc_upload_mesh(v, 4, idx, 6);
NcMat4 vp = nc_mat4_multiply(projection, view);
if (nc_bounds_in_frustum(nc_transform_bounds(mesh.bounds, model_matrix), vp))
    nc_draw_mesh(mesh, model_matrix, texture, NC_WHITE);
```

Models: `nc_load_model("thing.obj")` (picks up `thing.png` as the material
when present), `nc_draw_model(model, pos, scale, tint)`,
`nc_draw_model_ex(model, pos, rotation_euler_deg, scale, tint)`,
`nc_unload_model`. The whole set is covered by `tests/test_model.c`
(152 checks) against fixtures in `examples/assets/`.

### Animated models

`nc_load_model` accepts OBJ, glTF and GLB files. For a self-contained glTF
or GLB, `nc_load_gltf_from_memory(data, bytes)` copies the input. File-based
models can also reference external buffers and textures. Release a model
once with `nc_unload_model`; a second call on the same handle logs a
warning and does nothing (the model registry detects stale copies).

**Scene queries** (all use the current pose, before the draw-time model
transform): `nc_get_model_node_count`, `nc_get_model_node_name`,
`nc_get_model_node_parent`, `nc_get_model_node_transform` (world matrix),
`nc_get_model_camera_count` / `nc_get_model_camera(index, &out)` for glTF
cameras (perspective and orthographic). `nc_reset_model_pose` restores
the bind pose.

Inspect clips with `nc_get_model_animation_count`,
`nc_get_model_animation_name` and `nc_get_model_animation_duration`.
`nc_sample_model_animation(model, clip, seconds, loop)` poses the scene at
an arbitrary time (clamped when not looping, wrapped modulo the duration
when looping) and `nc_blend_model_animations` mixes two sampled poses.
For manual playback, zero-initialize an `NcModelPlayer`, call
`nc_play_model_clip` and advance it with `nc_update_model_player`.
Set `root_node` to a node index to pull motion out of the pose into
`player.root_delta` each update (wrapping loops included); use `-1` to
keep root motion inside the pose. Replaying with a `fade_seconds`
crossfades from the previous clip automatically.

[Example 20](../examples/20_model_states.c) uses a state machine instead.
The state table maps indices to clip numbers and looping behavior.
Transition rules are evaluated in array order at the start of an update.
The first match changes the state and starts a crossfade.

```c
const NcModelState states[] = {{0, true}, {1, false}};
const NcModelTransition rules[] = {
    {.from = 0, .to = 1, .required = 1, .fade_seconds = 0.1f},
    {.from = 1, .to = 0, .on_finish = true, .fade_seconds = 0.18f}
};
NcModelMachine machine;
if (nc_start_model_machine(model, &machine, states, 2, rules, 2, 0, -1))
{
    // Call once per frame with the current input mask and elapsed seconds.
    nc_update_model_machine(model, &machine, nc_key_pressed(NC_KEY_SPACE) ? 1u : 0u, dt);
}
```

Keep both tables alive and unchanged during playback. A rule requires all
`required` bits and no `forbidden` bits. Use `NC_MODEL_ANY_STATE` for a
shared source, `minimum_time` for a delay in seconds across loops, and
`on_finish` to wait for the end of a one-shot clip. A transition to the
current state is skipped. Use root node `-1` for motion in the pose or a
node index to consume `machine.player.root_delta` each update.

### Resizable meshes and the scene path

`nc_resize_mesh(mesh, vertices, vertex_count, indices, index_count)`
replaces vertex/index data of a *different* size on the same mesh handle:
GPU buffers grow geometrically and are reused whenever the new data fits,
and bounds are recomputed. Works on a zeroed mesh to grow it into
existence; stale or invalid arguments log and return false (see example
22).

For thousands of meshes, `nc_draw_scene(entries, count, max_distance)`
takes an array of `NcMeshDraw` (mesh, transform, texture, tint; optional
`bounds_center`/`bounds_radius` override), culls against the current 3D
camera frustum plus the optional distance cutoff, buckets survivors by
mesh/texture/tint and submits them in order (example 23 draws 5000 cubes).
`nc_draw_scene_atlas` takes `NcAtlasDraw` with CPU-side vertices whose UVs
are remapped into a `NcRectF` atlas tile before upload.

### Jobs, voxel helpers, PBR and shadows

`nc_run_job(fn, user, done)` queues work on the worker pool (cores-1 by
default, `nc_set_job_threads` before first job); `done` callbacks run on
the main thread inside `nc_poll_jobs()` — call it once per frame; GPU work
belongs there. `nc_wait_jobs()` blocks until everything finished. The
pool joins at `nc_close_window()`; on the web jobs run inline (example 24).

`nc_ray_vs_aabb` (slab method), `nc_ray_voxel` (DDA grid walk with a
`solid(x,y,z,user)` callback; returns hit cell, point, face normal,
distance) and `nc_sweep_aabb` (axis-separated box resolution with hit
flags) are pure math and work before a window exists (example 25).

`nc_set_material(metallic, roughness, specular)` sets glTF-style
metallic-roughness parameters for subsequent 3D draws (glTF models load
their factors per part). `nc_set_ibl(cubemap, strength)` enables
image-based lighting from an environment cubemap.

`nc_set_material_maps(&maps)` sets PBR texture maps for subsequent 3D
draws: `NcMaterialMaps` carries a normal map, an ORM map (R = ambient
occlusion, G = roughness, B = metallic) and an emissive map with its
factor; pass NULL to disable. The glTF loader imports all of them
(`normalTexture`, `occlusionTexture`/`metallicRoughnessTexture`,
`emissiveTexture` + `emissiveFactor`) and applies them per part
(example 27 toggles them at runtime).
Diagnostics: `nc_debug_gl_state(&state)` snapshots the GL state the
shadow path touches (framebuffer binding, draw buffer, viewport, depth
mask, glGetError) and `nc_read_screen_pixel(x, y)` reads one pixel of
the current frame; example 35 prints the state after every shadow-pass
stage plus the center pixel. Vulkan copies one pixel from the active
target or the last presented frame. GL state queries are unavailable
on native backends.

`nc_read_shadow_depth(out, count)` reads the last shadow pass's depth map
directly from its texture — the nearest recorded occluder per texel as
0 (near plane) to 1 (far plane); `nc_shadow_map_size()` gives the square
map's side. This is the reliable way to verify a shadow pass (framebuffer
readback after mid-frame FBO rebinds is unreliable on llvmpipe); example
30 prints occluder coverage per pass type. It cannot verify the lit
frame's darkening — that is the shading integral, not the map.

`nc_begin_shadow_pass(direction, center, extents)` re-records subsequent
draws from the sun into a depth-only framebuffer; `nc_end_shadow_pass`
returns to the camera and shades later draws against it. For cascaded
shadow maps, `nc_begin_cascaded_shadow_pass(direction, center, extents,
&camera, splits)` records `splits` (1..4) cascades side by side in one
depth atlas, each fitted to a slice of the camera's view depth; the scene
records once per cascade between the begin and `nc_end_shadow_pass`,
advancing tiles with `nc_next_shadow_cascade()`. Cascade transitions are
hard (no blend), and splits = 1 is exactly the single-cascade pass.
Example 31 demonstrates the shared GL and native cascade interface. Use
`+`/`-` to change the split count and `R` to print per-tile coverage without
forcing a GPU readback every frame. Spot and point
variants record a perspective depth map: `nc_begin_spot_shadow_pass(
position, direction, angle, range)` for the cone and
`nc_begin_point_shadow_pass(position, face, range)` for one face of a
point light's surroundings; the recorded map applies to the enabled light
that matches the pass origin. The next shadow pass replaces the previous map. The spot half-angle is in radians. Example 26 shows directional shadows with
PBR and IBL; example 29 shows spot and point shadows. Spot lights use a smooth cone. Raw shadow depth readback is available on GL and Vulkan.

### Lighting

```c
nc_set_ambient_light(NC_COLOR(30, 30, 45, 255));
nc_set_light(0, nc_make_directional_light((NcVec3){ 0.4f, -1, 0.3f }, NC_WHITE));
nc_set_light(1, nc_make_point_light((NcVec3){ 2, 2, 0 }, NC_ORANGE, 8.0f));
```

There are `NC_MAX_LIGHTS` (64) light slots. The per-draw selection cost
is negligible (example 32 measures 5000 draws at 8/32/64 lights with no
frame-time difference; the cull runs once per frame before the upload). The shader shades the
`NC_LIGHT_BATCH` (8) most relevant per draw: every enabled directional
light first in slot order, then point lights by a contribution score
(color energy over range, distance to the camera). `nc_light_count()`
reports how many lights are enabled. With eight or fewer enabled lights
the response is identical to the classic fixed slots. Example 28 orbits
a nine-lamp ring with the sun and watches the culling trade lights off.

`nc_world_to_screen3d(camera, world)` projects a point to window
coordinates ((-1, -1) when behind the camera).

Mesh level-of-detail: `nc_mesh_decimate(vertices, vertex_count,
indices, index_count, factor)` builds a decimated mesh from CPU-side
source arrays by grid clustering (cell size = the bounds' largest extent
times factor, vertices snapped to cell centers, duplicates welded,
degenerate triangles dropped). `nc_lod_pick(high, low, camera, center,
near, far)` selects between two levels by camera distance. Example 34
chains two picks to switch a 48-segment sphere between high, medium and
low detail at distances of 8 and 18 world units.

IQM (Inter-Quake Model) v2 files load through `nc_load_model` (`.iqm`):
one engine mesh per IQM mesh, position/UV/normal arrays onto the vertex
layout, base pose only (animated playback is glTF-only). Example 33 loads
a tetrahedron and a plate from one file. Example 36 imports static Model 3D geometry alongside animated glTF.

## Images

`nc_load_image(path)` (PNG/BMP/JPG/...), `nc_gen_image_color(w, h, color)`,
`nc_image_copy(img)`, `nc_image_draw_pixel(&img, x, y, color)`,
`nc_load_image_from_screen()`, `nc_take_screenshot("out.png")`,
`nc_unload_image(img)`. Textures: `nc_load_texture(path)`,
`nc_load_texture_from_image(img)`, `nc_set_texture_filter(tex,
NC_FILTER_POINT / _LINEAR / _TRILINEAR)`, `nc_unload_texture(tex)`.

```c
nc_set_texture_wrap(tex, NC_WRAP_REPEAT);
if (nc_generate_texture_mipmaps(&tex))
    nc_set_texture_filter(tex, NC_FILTER_TRILINEAR);
int actual = nc_set_texture_anisotropy(tex, 8);
```

Use a source rectangle larger than the image to tile it. Both axes
use `NC_WRAP_CLAMP` by default. `NC_WRAP_MIRROR` alternates direction.
Mip generation updates the passed handle, so regenerate after changes
to level zero and use the updated handle when selecting trilinear
filtering. Without mipmaps, trilinear uses linear filtering. Anisotropy
returns the applied level, 1 when unsupported or disabled, and 0 for
invalid textures. See example 04.

For precompressed assets, check `nc_is_texture_format_supported(format)`.
`nc_load_compressed_texture(data, bytes, width, height, format)` reads
one raw mip level. Each 4×4 block occupies 8 bytes for BC1 RGB or ETC2
RGB and 16 bytes for BC3 RGBA, ETC2 RGBA or ASTC 4×4 RGBA. Round each
dimension up to a whole block when calculating the byte count.
Unsupported formats and mismatched sizes return an empty texture.
Example 04 uses a single BC1 block.

## Math

`NcVec2/3/4` add/sub/scale/dot/cross/length/normalize/lerp;
`NcMat4` identity/multiply/translate/scale/rotate_x/y/z/ortho/perspective/
look_at, `nc_vec3_transform`; helpers `nc_clamp`, `nc_lerp`,
`nc_fade(color, alpha)`. Angles in the public API are degrees.


## Platforms

Nocturne builds for Linux (X11 and Wayland in one library; GLFW
selects at runtime from the session, and the engine logs the choice as
`windowing backend: x11|wayland`), macOS (Cocoa/NSGL, auto-detected by
`make`), Windows (Win32/WGL, native MSVC via CMake or MinGW via
`make windows`) and the browser (Emscripten/WebGL2 via `make web`).
Platform-conditional game code:

| Macro | Defined when |
|---|---|
| `NC_PLATFORM_WEB` | building with Emscripten (`make web`) |

Notes for the web build:

- `make web` writes the library, every example and a playground index
  into `build/web/`; serve it with any static file server.
- The blocking main loop (`while (!nc_window_should_close())`) works
  unchanged in the browser; the frame limiter yields to the browser's
  event loop instead of sleeping.
- Shaders are written once in the desktop GLSL dialect; the web build
  translates them to GLSL ES 300 (version directive, precision
  statements, `attribute`/`varying` -> `in`/`out`, `texture2D` ->
  `texture`, `gl_FragColor` -> a declared output).
- Audio uses WebAudio; browsers only start audio after the first user
  gesture (a click or key press), as their autoplay policies require.
- Files written to `/tmp` (scratch assets, screenshots) live in the
  in-memory filesystem; screenshots are not saved to the user's disk.

### Running without a GPU

Nocturne needs any OpenGL 2.1-class driver — including software ones.
On Mesa systems (Linux) the llvmpipe software rasterizer runs the whole
engine with no GPU at all, which is also how the test suite runs in CI
(under Xvfb) and how games work in VMs and containers. The renderer in
use is logged at window open (`OpenGL <version> (<renderer>)`), and the
pixel-readback render tests are deterministic under llvmpipe.

## Shaders, render textures, render stats (0.2.0)

```c
// A custom shader over the whole 2D pipeline (shapes, textures, text).
NcShader shader = nc_load_shader("vs.glsl", "fs.glsl");
int tint = nc_get_shader_location(shader, "uTint");
float red[4] = { 1, 0, 0, 1 };
nc_set_shader_value(shader, tint, red, 4);
nc_begin_shader_mode(shader);
nc_draw_rectangle(0, 0, 100, 100, NC_WHITE);
nc_end_shader_mode();
nc_unload_shader(shader);
```

Custom shaders see the 2D pipeline vertex contract: attributes `aPos`
(vec2), `aColor` (vec4), `aUV` (vec2) and uniforms `uMvp` (mat4),
`uTexture` (sampler2D) — GLSL 120 style. Uniform values apply per batch
flush; restart the mode to change them mid-frame. In debug builds
shaders loaded from files hot-reload on save, and `nc_reload_shader()`
is always available.

```c
// Draw offscreen, then use it like any texture.
NcRenderTexture rt = nc_load_render_texture(512, 512);
nc_begin_texture_mode(rt);       // coordinates run 0..512
nc_clear(NC_NOCTURNE);
nc_draw_circle(256, 256, 100, NC_ORANGE);   // 2D ...
nc_begin_mode3d(camera);                     // ... and 3D both work
nc_draw_cube(nc_vec3(0, 1, 0), nc_vec3(2, 2, 2), NC_RED);
nc_end_mode3d();
nc_end_texture_mode();
nc_draw_texture(rt.texture, 0, 0, NC_WHITE); // orientation is correct
nc_unload_render_texture(rt);
```

For a fullscreen effect, load `nc_load_post_effect(NC_POST_VIGNETTE)`
once. `NC_POST_CRT`, `NC_POST_BLOOM` and `NC_POST_FXAA` are also available.
Example 16 cycles through them with Space. Use linear filtering for FXAA.

`nc_draw_fullscreen_pass(source, shader)` draws into the current window or
render texture with blending disabled for the pass. It supplies
`uTexelSize` as the reciprocal source dimensions for custom shaders.
Call outside 3D and shader modes. Chain passes by alternating targets,
since sampling the current output is rejected. Release the effect with
`nc_unload_shader`.

For antialiasing use `nc_load_render_texture_msaa(w, h, 4)` as in
example 16. A positive sample count is required. Check `rt.samples`
for the selected count (1 on fallback). On GL, color and depth resolve into
the sampleable textures at the end of texture mode and before readback.
Reading back mid-frame allows further drawing to the same target.

Single-sample targets have a color texture and a sampleable depth texture. Everything
scissor/camera related works in target coordinates, and
`nc_load_image_from_screen()` inside texture mode reads the target.

```c
// What did the GPU actually do last frame?
NcRenderStats s = nc_get_render_stats();
printf("%d draw calls, %d triangles\n", s.draw_calls, s.triangles);
```


### Native shader formats

OpenGL uses the GLSL interface above. The native drivers use the layout in
[`draw.glsl`](../platform/gpu/draw.glsl). Use `nc_load_shader` for files or
`nc_load_shader_from_memory` for a pair of byte ranges. To keep the default
vertex shader, pass `NULL, 0` for the first range as in
[example 15](../examples/15_shaders.c).

| Driver | Input | Entry |
|---|---|---|
| Vulkan | SPIR-V binary or 2D GLSL source with Shaderc | `main` |
| Metal | Metal shading language source | `main0` |
| D3D11 | HLSL shader model 5 source | `main` |

The fragment stage receives UV at location 0 and tinted RGBA at location 1.
The primary texture and sampler use slot 0. Vulkan uses set 1, bindings 0
and 32 respectively. Bind a cubemap at texture slot 1 via `uCube`.
The fragment constant buffer at binding 1 holds 21 consecutive 16-byte
slots named `u0` through `u20` in Nocturne. A matrix occupies four slots.
`uTexelSize` aliases `u20` for fullscreen passes. Call `nc_reload_shader`
explicitly for native file shaders. A failed reload keeps the old shader.

When CMake finds the Shaderc shared library, Vulkan also accepts the 2D
GLSL interface via `nc_load_shader_from_string` and text files via
`nc_load_shader`. Put declarations before functions, one variable per
declaration. Use the standard vertex inputs and `uMvp`, with varyings
`vUV` and `vColor`. Fragment uniforms may use the primary `sampler2D`,
float and signed integer scalars and vectors, and `mat4`. The limit is
21 slots including four per matrix. For other interfaces, supply SPIR-V
using the native layout above. File reload is explicit on Vulkan.

Native targets expose resolved color, with four samples for MSAA requests
of at least four on supported devices. Single-sample targets also expose
`rt.depth`, owned by the render target. Native multisample depth resolve
remains unavailable.

## Renderer integration

`src/nc_gfx.c` dispatches rendering through a link-time `NcGfxDriver`.
The operation list in `src/nc_gfx_api.h` generates the table layout and
the entry points. It uses Nocturne types, numeric handles and byte sizes.
The GL implementation is registered in `src/nc_gl_device.c`. Desktop GL,
GLES and WebGL2 use the same implementation with different context setup
and shader translation.

For an internal driver build, configure CMake with
`-DNOCTURNE_RENDERER_SOURCE=/absolute/path/to/driver.c`. Include
`nc_internal.h` followed by `nc_gfx.h` and define
`const NcGfxDriver nc__custom_driver` with every operation populated.
CMake removes the six default driver modules from this target. The
driver owns graphics objects, batching, render state, frame statistics,
target switching and readback. Keep queued draws ordered across state
changes and resource destruction. Handle a zero texture as white for
shape and mesh submissions. The host still owns presentation. This is
an internal C interface and can change between releases.

## Scenes and screen-space effects

[Orbit](../examples/36_orbit.c) loads a textured glTF character, samples its
animation and draws it in both the light and camera passes. Run the example
from the repository root so the relative asset paths resolve.

- `nc_load_model` accepts binary Model 3D (`.m3d`) and its ASCII form
  (`.a3d`). It imports static triangle geometry, UVs, colors and normals
  into one mesh. For animated characters use glTF. Load trusted asset files.
- `nc_draw_scene_graph(nodes, count, max_distance)` consumes a parent-first
  array. Give roots parent -1 and transform-only nodes an empty mesh.
  Each child inherits the parent's transform and visibility. Missing or
  forward parents hide that branch. The return value counts visible meshes
  after world-space frustum and optional distance culling. The caller owns
  meshes and textures.
- `nc_draw_ssao(target, radius_pixels, strength)` composites a completed
  render target using 16 nearby depth samples. Begin with 12 pixels and
  strength 1. Draw outside shader and 3D modes to a different target.
  Native backends need a single-sample source for depth access.
- `nc_draw_lit_sprite(diffuse, normals, dest, ambient, lights, count)`
  uses up to eight point lights. Coordinates and radius use source pixels,
  with positive Z toward the viewer. Normal maps encode XYZ in RGB from
  0 through 255. Alpha on the light colors controls intensity.

## Tiled maps

[Island](../examples/37_island.c) uses an external TSX tileset. The same
scene is included as a TMJ with an inline tileset. The loader accepts finite
orthogonal TMJ arrays and TMX CSV layers, atlas tilesets at the map tile
size, external TSJ/TSX references, offsets, opacity, visibility, flip flags
and animation durations. Paths resolve relative to the containing file.
Infinite chunks, compressed layers and image collections are outside this
import profile.

```c
NcTileMap *map = nc_load_tilemap("examples/assets/island.tmj");
// Inside the drawing loop
nc_update_tilemap(map, nc_get_frame_time());
nc_begin_mode2d(camera);
nc_draw_tilemap(map, NULL);
nc_end_mode2d();
// At shutdown
nc_unload_tilemap(map);
```

A null view uses the current camera and target dimensions. Pass a world
rectangle for a smaller viewport. `nc_tilemap_layer` returns borrowed
metadata. Edit visibility, opacity or offset there. `nc_tile_gid` strips
transform flags. `nc_tilemap_collides` tests a world-space box against the
selected layer's solid tiles and tile-local collision rectangles, including
flips. Set the boolean tile property `solid` for a full-cell collider.
Collision uses the logical tile regardless of the displayed animation frame.

## Unicode and rich text

`nc_utf8_decode` reads one scalar from a byte range. Malformed input consumes
one byte and yields U+FFFD. `nc_utf8_encode` writes up to four bytes plus a
terminator. `nc_utf8_valid` rejects overlong encodings, surrogates and
out-of-range values. `nc_utf8_length` counts scalars, including replacements.

For portable layout, give `NcTextStyle` an ordered array of fonts. Each
`NcTextSpan` supplies UTF-8 text, color and pixel height. Width zero disables
wrapping. Positive widths break at spaces and then at glyph boundaries.
`nc_measure_rich_text` and `nc_draw_rich_text` share layout and return the
occupied size. Keep fonts alive until drawing completes. Use
`nc_load_sdf_font` with a TrueType outline and codepoint list or
`nc_load_msdf_font` with an msdf-atlas-gen JSON descriptor and linear RGB
PNG. Release both with `nc_unload_font`. Rebuild clients after the new
`NcFont` fields.

For contextual shaping, install PangoCairo development files and enable
`-DNOCTURNE_PANGO=ON` in CMake or `PANGO=1` with Make. Use a fresh build
directory when changing this setting. `nc_shape_text` takes the same spans,
a comma-separated list of system font families, width and alignment.
Pango uses HarfBuzz for shaping, bidi layout and system font fallback.
Arabic, Indic scripts and color emoji need fonts covering those characters.
Cache the returned texture and unload it with `nc_unload_texture`.
`nc_text_shaping_available()` reports build support. Without this option,
`nc_shape_text` returns an empty texture and the portable renderer remains
available.
