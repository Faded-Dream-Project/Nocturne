# Nocturne
Nocturne is a simple, easy-to-use C library for making 2D and 3D games, part of the Faded Dream Project.

It wants to feel like a small toolbox, not a framework: one window, one main
loop, plain C99, and a naming scheme you can guess without looking it up.

[![CI](https://github.com/Faded-Dream-Project/Nocturne/actions/workflows/ci.yml/badge.svg)](https://github.com/Faded-Dream-Project/Nocturne/actions/workflows/ci.yml)

## Status

Nocturne is under active development in phases (the full plan is the
[roadmap](docs/roadmap.md)). What exists **right now**:

| Phase | Area | Status |
|---|---|---|
| 1 | Foundation: window/input/timing, 2D drawing, audio, gamepads, 3D, images, examples and docs | **done** |
| 2 | Make it usable by others: zlib license, CI on every push (gcc/clang, sanitizers, valgrind, CMake), install support (pkg-config + `find_package`), amalgamation build, release pipeline | **done** |
| 3 | Platforms: Windows (MinGW and MSVC), web (Emscripten/WebGL2), macOS (Cocoa/NSGL), Linux X11 + Wayland in one binary, software rendering without a GPU — all in CI | **in progress** — mobile pending |
| 4 | Renderer core and shaders: custom shaders with hot reload, render textures with depth, render statistics | **in progress** — backend abstraction and automatic batching pending |

The public API is the single header `nocturne.h` — everything Nocturne offers
is declared there, documented inline.

## Quick start

A complete program (see `examples/01_hello_window.c`):

```c
#include "nocturne.h"

int main(void)
{
    nc_open_window(800, 450, "Nocturne: hello window");
    nc_set_target_fps(60);

    while (!nc_window_should_close())
    {
        nc_begin_drawing();
        nc_clear(NC_NOCTURNE);
        nc_end_drawing();
    }

    nc_close_window();
    return 0;
}
```

## API naming conventions

| Thing | Style | Examples |
|---|---|---|
| Types | `NcXxx` | `NcColor`, `NcVec2`, `NcKey` |
| Functions | `nc_xxx` | `nc_open_window`, `nc_draw_circle` (later) |
| Queries | `nc_get_xxx` | `nc_get_fps`, `nc_get_mouse_x` |
| Setters | `nc_set_xxx` | `nc_set_target_fps`, `nc_set_window_title` |
| Constants / enums | `NC_XXX` | `NC_KEY_A`, `NC_MOUSE_BUTTON_LEFT`, `NC_NOCTURNE` |

## Building

One command builds the library and all examples:

```sh
./build.sh        # or just: make
```

Requirements on Debian/Ubuntu (everything else is vendored):

```sh
sudo apt install build-essential \
     libx11-dev libxcursor-dev libxrandr-dev libxinerama-dev \
     libxi-dev libxkbcommon-dev libwayland-dev
```

One build covers both Linux window systems: X11 and Wayland are
compiled into the same library, and GLFW picks at runtime from the
session (`XDG_SESSION_TYPE`, `WAYLAND_DISPLAY`/`DISPLAY`). The engine
logs the active backend at window open
(`windowing backend: x11` or `wayland`), and CI runs the full test
suite against each of them separately.

A CMake build is also provided for other setups:

```sh
cmake -B build && cmake --build build
```

### Choosing a graphics profile

The default desktop build uses a compatibility context. Linux systems
with EGL and OpenGL ES 3, including ARM boards with a desktop session,
can use the same shaders and rendering API as the WebGL2 build.

```sh
make GRAPHICS=gles3 all check  # build-gles3/
make GRAPHICS=gl33 all check   # build-gl33/
```

With CMake, configure a separate build directory with
`-DNOCTURNE_GRAPHICS=gles3` or `-DNOCTURNE_GRAPHICS=gl33`.
The GLES path needs a running X11 or Wayland session and the driver's
EGL and GLES libraries. Direct DRM/KMS display output is pending.
See examples 02–04 for window controls, blending and texture sampling,
and example 16 for multisampled offscreen rendering.

### Building on Windows with MSVC

Use Visual Studio 2022 with the Desktop development with C++ workload,
a Windows SDK and CMake 3.21 or newer. From the repository root, run

```powershell
cmake -S . -B build-msvc -G "Visual Studio 17 2022" -A x64
cmake --build build-msvc --config Release --parallel
.\build-msvc\examples\Release\01_hello_window.exe
ctest --test-dir build-msvc -C Release --output-on-failure
```

The static library is `build-msvc/Release/nocturne.lib`. MSVC uses C11
mode for the library's C99 syntax. To install the library, header and
`Nocturne::nocturne` CMake target, run
`cmake --install build-msvc --config Release --prefix build-install`.

The graphics tests need a desktop with OpenGL 2.1. The Windows CI job
builds all examples and tests and runs the audio suite, which can run
without a display or audio device.

### Cross-compiling for Windows (from Linux)

With MinGW-w64 installed, one target produces the library, every example
and the test programs as static Windows (Win32/WGL) executables:

```sh
sudo apt install gcc-mingw-w64-x86-64   # Debian/Ubuntu
make windows
```

Outputs land in `build-windows/` (`*.exe`, linked fully static: no MinGW
runtime DLLs need to ship with the game). The same build runs in CI on
every push.

### Building for the browser (Emscripten)

With the [Emscripten SDK](https://emscripten.org/) installed, one target
builds the library, every example and a playground page as WebGL2 browser
pages:

```sh
make web
python3 -m http.server -d build-web   # then open http://localhost:8000
```

The same example source compiles for desktop and web unchanged: the
blocking game loop keeps working in the browser, and shaders written in
the desktop GLSL dialect are translated to GLSL ES 300 automatically.
`NC_PLATFORM_WEB` is defined when building for the browser (details in
`docs/API.md`).

### Building on macOS

`make` auto-detects macOS (Cocoa windows, NSGL contexts, CoreAudio
through miniaudio); nothing needs installing, everything else is
vendored:

```sh
make
make check
```

Universal (Apple Silicon + Intel) builds work by passing both arches:

```sh
make CFLAGS='-arch arm64 -arch x86_64'
```

Outputs land in `build/` (`build-cmake/` for CMake):

- `build/libnocturne.a` — the library, bundling the vendored dependencies
- `build/libnocturne_all.a` — the same, with all Nocturne code as one
  translation unit (`make amalgamation`; see `nocturne_all.c`)
- `build/examples/*` — one runnable example per feature

### Installing and using in your game

```sh
make install PREFIX=/usr/local        # or any prefix; sudo as needed
```

installs `nocturne.h` into `include/`, `libnocturne.a` into `lib/`, and a
pkg-config file into `lib/pkgconfig/`. Then compile a game with:

```sh
cc my_game.c $(pkg-config --cflags --libs nocturne) -o my_game
```

CMake users can `find_package(Nocturne 0.1 REQUIRED)` and link
`Nocturne::nocturne` (the install ships `NocturneConfig.cmake`). The
single-file `nocturne_all.c` is also available if you prefer compiling
Nocturne as one translation unit inside your own build.

Prebuilt static libraries are attached to every tagged release under
[Releases](https://github.com/Faded-Dream-Project/Nocturne/releases).

### Running the tests

```sh
make check
```

Tests need a display; the runner uses `$DISPLAY` if set and otherwise starts
Xvfb automatically (install `xvfb` to run them headless). On macOS they
run directly. No GPU is needed either way: the suite runs on Mesa's
software rasterizer (llvmpipe) — the same path games use in VMs,
containers and old hardware (see `docs/API.md`).

## Examples

| Program | Shows |
|---|---|
| `examples/01_hello_window.c` | window, main loop, frame rate control |
| `examples/02_input_basics.c` | keyboard presses, mouse buttons/position, wheel, FPS |
| `examples/03_shapes.c` | rectangles, lines, circles, rings, triangles, polygons |
| `examples/04_textures.c` | texture draw variants, tints, flips, screenshots |
| `examples/05_sprite.c` | sprites with pivot, rotation, scale, trails |
| `examples/06_text.c` | built-in font, custom fonts, scaling, measuring |
| `examples/07_camera2d.c` | camera follow, zoom, rotation, world picking |
| `examples/08_audio_sound.c` | procedural sound effects, overlapping playback |
| `examples/09_audio_music.c` | music streaming, seek bar, pause/resume |
| `examples/10_gamepad.c` | live gamepad state: buttons, sticks, triggers |
| `examples/11_camera3d.c` | orbiting 3D camera, grid, primitives |
| `examples/12_primitives.c` | cubes, spheres, cylinders, planes, 3D lines |
| `examples/13_lighting.c` | Blinn-Phong lighting: 3 orbiting point lights, ambient |
| `examples/14_model.c` | .obj model loading and textured/untextured drawing |
| `examples/15_shaders.c` | custom shaders: uniforms, shader mode, live render stats |
| `examples/16_render_texture.c` | offscreen targets, minimaps, mirrors, 2D+3D in one target |
| `examples/17_particles.c` | automatically batched 3D fountain, bursts, presets and 2D cursor trail |
| `examples/18_split_screen.c` | split-screen cameras, sprite animation, timers and tween sequences |

Each is built by `make` and prints its own instructions. `docs/API.md` is the
full API tour.

## Testing

`make check` runs the test programs in `tests/` — over 190 checks covering the
window/loop machinery, pixel-verified 2D and 3D rendering (framebuffer
readback), audio state machines and input guards. Tests need a display; the
runner starts Xvfb automatically when `$DISPLAY` is unset (install `xvfb`).

## Project layout

```
nocturne.h          single public header (the whole API)
src/                library implementation, one module per file
  nc_core.c         lifecycle, main loop, timing, logging
  nc_window.c       window properties
  nc_input.c        keyboard/mouse state
  nc_gamepad.c      gamepad state
  nc_post.c         fullscreen post-processing shaders
  nc_gfx.c          graphics profile selection and renderer lifetime
  nc_gl.[ch]        internal GL declarations + loader (no system GL headers)
  nc_draw2d.c       batched 2D renderer, textures, sprites, camera2d
  nc_shapes2d.c     shape primitives
  nc_font.c         font baking + text rendering
  nc_audio.c        sounds and music (miniaudio)
  nc_draw3d.c       3D shader, camera3d, primitives, lighting
  nc_mesh.c         mesh generation + OBJ loading
  nc_math.c         vector/matrix/color helpers
  nc_image.c        images, screen capture, screenshots
  nc_texture.c      texture upload/filtering
examples/           one small program per feature
tests/              headless-testable checks (run with `make check`)
docs/API.md         full API tour
docs/CODE_STYLE.md  the code style the project follows
docs/roadmap.md     project roadmap: phases, targets, risks
nocturne_all.c      single-translation-unit build of the whole library
third_party/        vendored GLFW, stb, miniaudio — see third_party/README.md
```

## Dependencies

Only three small, well-known libraries, all vendored in `third_party/` with
their licenses (see `third_party/README.md` for versions and links):

- **GLFW** (zlib) — windowing, context and input platform layer
- **stb** (public domain) — image decoding, font baking, OGG decoding
- **miniaudio** (MIT-0) — audio device, decoding, mixing

OpenGL functions are loaded by Nocturne itself; no GL headers or loader
library are needed on the build machine.

## Roadmap

The full roadmap — platforms, renderer backends, glTF, tilemaps, audio
buses, and everything else planned through 1.0 and beyond — lives in
[docs/roadmap.md](docs/roadmap.md).

## Contributing

See [CONTRIBUTING.md](CONTRIBUTING.md). The short version: plain C99,
one public header, safe by default, every feature ships with an example,
a doc entry and tests, and warnings are errors.

## License

Nocturne is licensed under the **zlib license** — see [LICENSE](LICENSE).
That is the same license as GLFW (and raylib), so Nocturne and its
windowing layer never disagree on what you may do with them. The vendored
third-party libraries keep their own permissive licenses (see
[third_party/README.md](third_party/README.md)).
