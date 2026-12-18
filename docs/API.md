# Nocturne API reference

Everything lives in the single header `nocturne.h`; this document is the
tour. Naming: types `NcXxx`, functions `nc_xxx` (queries `nc_get_xxx`,
setters `nc_set_xxx`), constants/enums `NC_XXX`. All functions are safe to
call before a window exists or with invalid handles: they log and become
no-ops instead of crashing.

**Contents:** [Core](#core) · [Input](#input) · [2D drawing](#2d-drawing) ·
[Fonts & text](#fonts--text) · [Camera2D](#camera2d) · [Audio](#audio) ·
[3D](#3d) · [Images](#images) · [Math](#math)

---

## Core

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

## 2D drawing

Blending: `nc_set_blend_mode(NC_BLEND_ALPHA / _ADD / _MULTIPLY / _NONE)`.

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

## 3D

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

Models: `nc_load_model("thing.obj")` (picks up `thing.png` as the material
when present), `nc_draw_model(model, pos, scale, tint)`,
`nc_draw_model_ex(model, pos, rotation_euler_deg, scale, tint)`,
`nc_unload_model`.

Lighting (Blinn-Phong):

```c
nc_set_ambient_light(NC_COLOR(30, 30, 45, 255));
nc_set_light(0, nc_make_directional_light((NcVec3){ 0.4f, -1, 0.3f }, NC_WHITE));
nc_set_light(1, nc_make_point_light((NcVec3){ 2, 2, 0 }, NC_ORANGE, 8.0f));
```

`nc_world_to_screen3d(camera, world)` projects a point to window
coordinates ((-1, -1) when behind the camera).

## Images

`nc_load_image(path)` (PNG/BMP/JPG/...), `nc_gen_image_color(w, h, color)`,
`nc_image_copy(img)`, `nc_image_draw_pixel(&img, x, y, color)`,
`nc_load_image_from_screen()`, `nc_take_screenshot("out.png")`,
`nc_unload_image(img)`. Textures: `nc_load_texture(path)`,
`nc_load_texture_from_image(img)`, `nc_set_texture_filter(tex,
NC_FILTER_POINT / _LINEAR)`, `nc_unload_texture(tex)`.

## Math

`NcVec2/3/4` add/sub/scale/dot/cross/length/normalize/lerp;
`NcMat4` identity/multiply/translate/scale/rotate_x/y/z/ortho/perspective/
look_at, `nc_vec3_transform`; helpers `nc_clamp`, `nc_lerp`,
`nc_fade(color, alpha)`. Angles in the public API are degrees.


## Platforms

Nocturne builds for Linux (X11 and Wayland in one library; GLFW
selects at runtime from the session, and the engine logs the choice as
`windowing backend: x11|wayland`), macOS (Cocoa/NSGL, auto-detected by
`make`), Windows (Win32/WGL, cross-compiled from Linux with MinGW via
`make windows`) and the browser (Emscripten/WebGL2 via `make web`).
Platform-conditional game code:

| Macro | Defined when |
|---|---|
| `NC_PLATFORM_WEB` | building with Emscripten (`make web`) |

Notes for the web build:

- `make web` writes the library, every example and a playground index
  into `build-web/`; serve it with any static file server.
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

Targets have a color texture and a sampleable depth texture. Everything
scissor/camera related works in target coordinates, and
`nc_load_image_from_screen()` inside texture mode reads the target.

```c
// What did the GPU actually do last frame?
NcRenderStats s = nc_get_render_stats();
printf("%d draw calls, %d triangles\n", s.draw_calls, s.triangles);
```
