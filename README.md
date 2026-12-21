# Nocturne
Nocturne is a simple, easy-to-use C library for making 2D and 3D games, part of the Faded Dream Project.

It wants to feel like a small toolbox, not a framework: one main window, one main
loop, plain C99, and a naming scheme you can guess without looking it up.

[![CI](https://github.com/Faded-Dream-Project/Nocturne/actions/workflows/ci.yml/badge.svg)](https://github.com/Faded-Dream-Project/Nocturne/actions/workflows/ci.yml)

## Status

Nocturne is under active development in phases (the full plan is the
[roadmap](docs/roadmap.md)). What exists **right now**:

| Phase | Area | Status |
|---|---|---|
| 1 | Foundation: window/input/timing, 2D drawing, audio, gamepads, 3D, images, examples and docs | **done** |
| 2 | Make it usable by others: zlib license, CI on every push (gcc/clang, sanitizers, valgrind, CMake), install support (pkg-config + `find_package`), amalgamation build, release pipeline | **done** |
| 3 | Desktop, browser, Android NativeActivity, iOS UIKit, Linux DRM/KMS and Mesa software rendering | **implemented** |
| 4 | GL/GLES/WebGL2, Vulkan, Metal, D3D11, shaders, render targets, instancing and render stats | **validation pending** |
| 5 | Animated glTF, OBJ, IQM, M3D, PBR, shadows, SSAO, scene graphs and sprite lighting | **implemented** |
| 6 | Tiled maps, particles, Unicode, SDF/MSDF fonts, rich text and optional shaping | **implemented** |
| 7 | Audio playback, capture, spatial sound and mixer effects | **implemented** |
| 8 | [Input](docs/API.md#input), gestures, actions, replay and optional SDL3 tool windows | **implemented** |
| 9 | [Collision, picking, spatial indexes, navigation and optional 2D physics](docs/API.md#collision-and-navigation) | **implemented** |

Display and touchscreen input work on a physical Android device with the
debug APK. The [roadmap](docs/roadmap.md) tracks remaining checks for
mobile lifecycle events, iOS builds and direct display output.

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
| Functions | `nc_xxx` | `nc_open_window`, `nc_draw_circle` |
| Queries | `nc_get_xxx` | `nc_get_fps`, `nc_get_mouse_x` |
| Setters | `nc_set_xxx` | `nc_set_target_fps`, `nc_set_window_title` |
| Constants / enums | `NC_XXX` | `NC_KEY_A`, `NC_MOUSE_BUTTON_LEFT`, `NC_NOCTURNE` |

## Building

Run `make` from the repository root. On Linux it builds the library and
all examples for Linux and Windows when MinGW is installed. Without MinGW,
it builds Linux and prints the package name you need for Windows.

| Command | Output |
|---|---|
| `make linux` | `build/linux/libnocturne.a` and `build/linux/examples/` |
| `make windows` | `build/windows/libnocturne.a` and `build/windows/examples/*.exe` |
| `make android` | `build/android/examples/19_touch-arm64-v8a-debug.apk` |
| `make web` | `build/web/index.html` and the browser examples |
| `make clean` | Removes the generated `build/` directory |

Make and CMake copy `examples/assets/` next to the desktop executables.
Keep that `assets/` directory with the examples when moving a build.

The same C files in `examples/` build for each platform. Run `make help`
for more targets or use `make V=1` to see compiler commands. `./build.sh`
runs Make in parallel.

For both desktop targets on Debian or Ubuntu, install the following packages.

```sh
sudo apt install build-essential gcc-mingw-w64-x86-64 \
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
cmake -S . -B build/cmake && cmake --build build/cmake
```

### Native graphics backends

OpenGL is the default. Choose a native backend at configure time. Each build
uses one driver and the same public drawing API.

| CMake value | Targets | Requirements |
|---|---|---|
| `vulkan` | Linux and Windows | Vulkan 1.3 development headers and loader, GPU driver with `VK_EXT_descriptor_buffer` |
| `d3d11` | Windows | Windows SDK or MinGW-w64, Direct3D feature level 11.0 |
| `metal` | macOS and iOS | Apple SDK with Metal and QuartzCore |

For example, on Debian install `libvulkan-dev` and `libshaderc-dev` alongside the desktop dependencies. Shaderc enables GLSL source loading and the shader tests. Precompiled SPIR-V works without it.

```sh
cmake -S . -B build/vulkan -DNOCTURNE_BACKEND=vulkan
cmake --build build/vulkan --parallel
ctest --test-dir build/vulkan --output-on-failure
```

On macOS or Windows, substitute `metal` or `d3d11` in both the directory
and backend option. For iOS, add `-DNOCTURNE_BACKEND=metal` to the
[simulator configuration](#building-for-ios). Built-in shaders ship with the
source. See [native shader formats](docs/API.md#native-shader-formats)
before porting custom GLSL.

### Choosing a graphics profile

The default desktop build uses a compatibility context. Linux systems
with EGL and OpenGL ES 3, including ARM boards with a desktop session,
can use the same shaders and rendering API as the WebGL2 build.

```sh
make linux GRAPHICS=gles3  # build/linux/gles3/
make linux GRAPHICS=gl33   # build/linux/gl33/
```

With CMake, configure a separate build directory with
`-DNOCTURNE_GRAPHICS=gles3` or `-DNOCTURNE_GRAPHICS=gl33`.
The windowed GLES path uses X11 or Wayland with EGL and GLES libraries.
For a direct display, use the [DRM/KMS build](#direct-linux-display).
See examples 02–04 for window controls, blending and texture sampling,
and example 16 for multisampled offscreen rendering.

### Direct Linux display

Use this target on a Linux console with a connected monitor and a GBM
driver. It builds without X11, Wayland or desktop GLFW libraries.

```sh
sudo apt install cmake pkg-config libdrm-dev libgbm-dev libegl-dev
cmake -S . -B build/kms -DNOCTURNE_KMS=ON
cmake --build build/kms --parallel
```

The executable is `build/kms/nocturne_game`. It needs DRM master access
and permission to read input devices. Set `NC_DRM_DEVICE=/dev/dri/card1`
to select a particular card. The host chooses a matching display mode
or the preferred mode and restores the previous CRTC on shutdown.

### Building for Android

On Debian 13 with the non-free repository enabled, install the tools once
for the whole system. ADB is optional for building.

```sh
doas apt install make cmake ninja-build python3 openjdk-21-jdk adb \
    google-android-platform-35-installer \
    google-android-build-tools-35.0.0-installer \
    google-android-ndk-r27c-installer
```

The build finds `/usr/lib/android-sdk` and Debian's active
`/usr/lib/android-ndk` automatically. No environment setup is needed.

```sh
make android                              # ARM64 touch example
make android GAME=examples/01_hello_window.c
make android GAME=game.c ABI=x86_64       # x86-64 emulator
```

Each invocation packages one game. Example APKs go in `build/android/examples/`
and other games go in `build/android/`. The filename includes the game name
and ABI. The default uses ARM64, GLES 3 and Android API 24 or newer.

To install the touch example on a connected device with USB debugging enabled, run

```sh
adb install -r build/android/examples/19_touch-arm64-v8a-debug.apk
```

Debug builds reuse `~/.android/nocturne-debug.keystore` across clean builds.
The first build copies your old project key if one exists. Use a separate
signing key for releases.

For unsigned output run `python3 platform/android/build.py`. The helper
accepts `--game`, `--abi`, `--tools`, `--sdk`, `--ndk` and `--debug-sign`.
Explicit paths take priority over `ANDROID_HOME` and `ANDROID_NDK_HOME`.
For other SDK installations without an explicit NDK path, the helper
selects the highest numbered installed NDK in the SDK's `ndk/` directory.
Switching a cached toolchain uses CMake 3.24 or newer.

### Building for iOS

On a Mac with Xcode and an installed iOS simulator SDK, run

```sh
cmake -S . -B build/ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS \
  -DCMAKE_OSX_SYSROOT=iphonesimulator -DCMAKE_OSX_DEPLOYMENT_TARGET=15.0
cmake --build build/ios --config Release --target nocturne_game -- CODE_SIGNING_ALLOWED=NO
```

For devices, configure a separate directory with `-DCMAKE_OSX_SYSROOT=iphoneos`
and configure signing in Xcode. UIKit manages the window and touch events.
GLES 3 is the default. Select native Metal with `-DNOCTURNE_BACKEND=metal`.
To keep GLES shaders and use Metal through ANGLE, supply
`-DNOCTURNE_ANGLE_ROOT=/path/to/ios-angle` with EGL headers in `include/`
and matching iOS libraries in `lib/`. See [native hosts](docs/API.md#native-hosts)
for the lifecycle contract and limitations.

The three native targets default to [example 19](examples/19_touch.c).
CMake accepts `-DNOCTURNE_GAME=/absolute/path/to/game.c`. Mobile games
use `int main(void)` with the same loop shown in Quick start.

### Building on Windows with MSVC

Use Visual Studio 2022 with the Desktop development with C++ workload,
a Windows SDK and CMake 3.21 or newer. From the repository root, run

```powershell
cmake -S . -B build/msvc -G "Visual Studio 17 2022" -A x64
cmake --build build/msvc --config Release --parallel
.\build\msvc\examples\Release\01_hello_window.exe
ctest --test-dir build/msvc -C Release --output-on-failure
```

The static library is `build/msvc/Release/nocturne.lib`. MSVC uses C11
mode for the library's C99 syntax. To install the library, header and
`Nocturne::nocturne` CMake target, run
`cmake --install build/msvc --config Release --prefix build/internal/install`.

The graphics tests need a desktop with OpenGL 2.1. The Windows CI job
builds all examples and tests and runs the audio suite, which can run
without a display or audio device.

### Cross-compiling for Windows (from Linux)

Run `make windows` to build only Windows binaries. The examples in
`build/windows/examples/` link statically and need no MinGW runtime DLLs.

### Building for the browser (Emscripten)

With the [Emscripten SDK](https://emscripten.org/) installed, one target
builds the library, every example and a playground page as WebGL2 browser
pages:

```sh
make web
python3 -m http.server -d build/web   # then open http://localhost:8000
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

The library and examples go in `build/macos/`. Use `make amalgamation`
to build `libnocturne_all.a` from a single Nocturne translation unit.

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
| `examples/19_touch.c` | mobile multitouch, lifecycle callbacks and desktop mouse fallback |
| `examples/20_model_states.c` | embedded glTF crystal with looping hover, jump input and an automatic return transition |
| [26 PBR shadow](examples/26_pbr_shadow.c) | animated glTF, IBL and a shadow toggle (Space) |
| [29 Spot shadow](examples/29_spot_shadow.c) | spot cone (S) and point face (P) shadows |
| [30 Shadow verification](examples/30_shadow_verify.c) | three depth-map checks; R repeats them |
| [31 Cascaded shadows](examples/31_csm.c) | four pillars, adjustable cascade count (+/-), atlas diagnostics (R) |
| [33 IQM](examples/33_iqm.c) | two meshes imported from one IQM v2 file |
| [34 Mesh LOD](examples/34_mesh_lod.c) | three levels of detail; move the camera with Left/Right |
| [36 Orbit](examples/36_orbit.c) | animated glTF robot, M3D fins, PBR lighting, shadows and SSAO |
| [37 Island](examples/37_island.c) | animated Tiled layers, collisions, normal-mapped sprite and multilingual text |
| [38 Mixer](examples/38_mixer.c) | [Audio](docs/API.md#audio) buses, 3D voice, filters, pitch shift, delay, reverb, custom loops and peak meters |
| [39 Input](examples/39_input.c) | record and replay mouse, touch, keyboard and gamepad actions |
| [40 Navigation](examples/40_navigation.c) | editable A* routes, BVH queries and swept rectangle collision |

Enable optional system font shaping and emoji with `make PANGO=1 linux` or
`cmake -S . -B build/shaped -DNOCTURNE_PANGO=ON`. This requires pkg-config,
PangoCairo development files and fonts for the scripts you want to display.

Each is built by `make` and prints its own instructions. `docs/API.md` is the
full API tour.

## Project layout

```
build/              generated files by platform, including internal build caches
nocturne.h          single public header (the whole API)
src/                library implementation, one module per file
  nc_core.c         lifecycle, main loop, timing, logging
  nc_window.c       window properties
  nc_input.c        input snapshots, actions, gestures and replay
  nc_tools.c        optional SDL3 tool windows
  nc_collision.c    shape, ray, sweep and picking queries
  nc_spatial.c      grid, quadtree and BVH indexes
  nc_navigation.c   A*, grid and navmesh paths
  nc_gamepad.c      gamepad state
  nc_post.c         fullscreen post-processing shaders
  nc_gfx.c          renderer dispatch and shared drawing helpers
  nc_gfx_api.h      internal graphics driver operations
  nc_gl_device.c    GL context selection, device resources and lifetime
  nc_gl.[ch]        internal GL declarations + loader (no system GL headers)
  nc_draw2d.c       batched 2D renderer, textures, sprites, camera2d
  nc_shapes2d.c     shape primitives
  nc_font.c         font baking + text rendering
  nc_audio.c        sounds and music (miniaudio)
  nc_draw3d.c       3D shader, camera3d, primitives, lighting
  nc_mesh.c         mesh generation + OBJ loading
  nc_gltf.c         glTF/GLB scenes, animation, skinning and root motion
  nc_particles.c    2D and 3D emitters
  nc_animation.c    atlases, sprite animation, tiled and nine-patch drawing
  nc_math.c         vector/matrix/color helpers
  nc_image.c        images, screen capture, screenshots
  nc_texture.c      texture upload/filtering
platform/           native Android, iOS and direct Linux display hosts
examples/           one small program per feature
tests/              headless-testable checks (run with `make check`)
docs/API.md         full API tour
docs/CODE_STYLE.md  the code style the project follows
docs/roadmap.md     project roadmap: phases, targets, risks
nocturne_all.c      single-translation-unit build of the whole library
third_party/        vendored GLFW, stb, miniaudio and cgltf — see third_party/README.md
```

## Dependencies

Libraries are vendored in `third_party/` with
their licenses (see `third_party/README.md` for versions and links):

- **GLFW** (zlib) — windowing, context and input platform layer
- **stb** (public domain) — image decoding, font baking, OGG decoding
- **miniaudio** (MIT-0) — audio device, decoding, mixing
- **cgltf** (MIT) — glTF and GLB parsing
- **Model 3D SDK** (MIT) — M3D and A3D import
- **cJSON and yxml** (MIT) — map and font metadata

Nocturne resolves OpenGL functions itself. Native targets also use the
platform SDKs and display libraries listed above.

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
