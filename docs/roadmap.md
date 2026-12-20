# Nocturne Roadmap

**Mission:** Nocturne becomes the engine behind every Faded Dream Games Project (FDGP) game, and the best small C game library available: smaller, faster, safer, better tested and better documented than raylib, on every platform FDGP ships to.

The repository contains 35 examples and seven test programs. Checked items describe code or tooling present in the repository. Hardware validation, CI results and release milestones are tracked separately. The counts under Phase 1 describe the original foundation milestone.

---

## Ground rules

These decide which features get built and how.

1. **Plain C99, one public header (`nocturne.h`), naming `nc_` / `Nc` / `NC_`.** Never break this. It is the main thing Nocturne has that raylib doesn't: a guessable API with no footguns.
2. **Safe by default.** Every function tolerates invalid handles and calls before init (already true). New features keep that rule.
3. **Every feature ships with an example, a doc entry and tests.** Rendering is verified by pixel readback and audio by state machines (already in place). The test suite is the lead over raylib, so it keeps growing.
4. **Minimal dependencies, all vendored.** Adding a dependency needs a written reason in `third_party/README.md`.
5. **API stability from 1.0.** Before 1.0 anything can change. After it, only additive changes inside a major version.
6. **FDGP games drive priorities.** When two items compete, the one a shipping FDGP game is blocked on goes first.

---

## Phase 1 — Foundation (done)

- [x] Window, OpenGL context, main loop, timing, FPS control
- [x] Keyboard, mouse (state + pressed/released edges), gamepad (16 pads, deadzone, hotplug callback)
- [x] Logging, vector/matrix/color math
- [x] 2D: batched shapes, textures, sprites, text (TTF baking + built-in font), Camera2D, scissor, blend modes
- [x] Audio: sounds, music streaming, volume/pitch/pan, PCM sounds
- [x] 3D: Camera3D, primitives, generated meshes, OBJ models, Blinn-Phong lighting
- [x] Images, screenshots, texture filtering
- [x] 14 examples, `docs/API.md`, 127 tests, Makefile + CMake builds

---

## Phase 2 — Make it usable by others (1.0 blockers) (done)

Nothing else matters if the library can't be legally used or reliably built.

- [x] **Pick a license.** zlib (same as raylib and GLFW, so no friction for FDGP or third parties). `LICENSE` added.
- [x] **CI on every push** (GitHub Actions): build + `make check` under Xvfb for Linux (gcc and clang), later Windows and macOS.
- [x] Compiler hardening in CI: `-Wall -Wextra -Wpedantic -Werror`, AddressSanitizer, UBSan, valgrind on tests.
- [x] Semantic versioning, `NC_VERSION_*` macros, `CHANGELOG.md`, git tags, GitHub Releases with prebuilt static libs. (Release workflow in place; per project decision the first tag ships only when every phase of this roadmap is complete.)
- [x] `CONTRIBUTING.md`, issue and PR templates, code style doc.
- [x] Install support: `pkg-config` file, CMake `find_package(Nocturne)` config, `make install` verified.
- [x] Single-file "amalgamation" build option (`nocturne_all.c`) so a game can compile Nocturne as one translation unit.

**Exit criteria** — A new user can clone, build and run all examples on Linux in under two minutes. The install job builds the examples and runs a separate consumer via pkg-config. A fresh SSH clone, Clang build with CMake and Ninja, and startup of all 35 OpenGL examples took 38 seconds on the Linux machine below. A temporary linker wrapper closed each loop after at most ten frames. All examples exited successfully, although example 29 printed a failed pixel check and audio examples used silent fallback.

---

## Phase 3 — Platforms

raylib runs on desktop, web, mobile and Raspberry Pi. FDGP games need the same reach.

- [x] **Windows builds** via GLFW Win32 and WGL. MinGW cross-compiles with `make windows`. CMake and the Windows CI job target MSVC x64, including examples, tests, installation and an audio test run.
- [ ] Confirm native MSVC results and run the Windows graphics suites.

- [x] **macOS** (Intel + Apple Silicon): Cocoa/NSGL, core-profile GL. Plan the Metal path (see Phase 4) because Apple's GL is deprecated. (Done: Cocoa/NSGL via GLFW's Objective-C sources, auto-detected by `make`; CI runs the full test suite on Apple Silicon plus a universal arm64 + x86_64 build check; releases ship a universal artifact. The legacy 2.1-class context covers everything the engine uses, so no core-profile work was needed; Metal stays a Phase 4+ item.)
- [x] **Linux Wayland** (GLFW Wayland backend alongside X11) and a runtime choice between them. (Done: one library carries both backends, GLFW selects at init from the session, and the engine logs the active one; the Wayland protocol bindings are pre-generated in the vendored tree. CI runs the whole test suite against headless weston with `DISPLAY` unset, so the Wayland path itself — not XWayland — is what gets tested. Compositors without input support were fixed in the vendored GLFW: weston's headless backend advertises no seat.)
- [x] **Web** via Emscripten (WebGL2 + WebAudio): the single biggest reach feature. Includes an in-browser example playground. (Done: `make web` builds every example plus the playground; input, audio, custom shaders and render textures all work in the browser; CI builds it on every push.)
- [x] **ARM Linux** windowed EGL and GLES 3 via `make GRAPHICS=gles3`, with an ARM64 CI job.
- [x] Linux DRM/KMS output with GBM scanout, EGL, page flips, evdev keyboard and pointer input, and display mode restoration.
- [x] **Android** NativeActivity, GLES 3, multitouch, pause/resume, surface replacement, and APK packaging.
- [x] Confirm display output and touchscreen input on a physical Android device with the debug APK.
- [x] **iOS** UIKit host, touch input, lifecycle handling and native Metal, GLES 3 via EAGL and an optional ANGLE Metal build.
- [ ] Validate Raspberry Pi scanout and mobile lifecycle transitions on physical hardware. Confirm the iOS simulator and ANGLE builds on Apple tooling.
- [x] Cross-compile recipes for Linux→Windows (MinGW) and CI-built release artifacts for all targets. (Done: the release workflow attaches Linux, Windows (MinGW), macOS universal and web-playground artifacts to every tagged release, all mirroring steps CI already runs on every push.)
- [x] **Software renderer fallback** so games run with no GPU/driver (VMs, CI, old hardware). Also used for deterministic rendering tests. (Done: Mesa's llvmpipe software rasterizer runs the entire engine — the full test suite in CI executes under Xvfb with no GPU, the renderer is logged at window open, and the pixel-readback render tests are deterministic there; documented in `docs/API.md`. A bundled custom CPU rasterizer was judged out of scope: it would duplicate what llvmpipe already provides.)

**Exit criteria:** every example builds and runs on Linux, Windows, macOS and the web, with CI proof.

---

## Phase 4 — Renderer core and shaders

- [x] Graphics context selection and lifetime in `src/nc_gl_device.c`. Desktop GL 3.3 core, GLES 3 and WebGL2 share shader translation.
- [x] **Renderer backend abstraction** through `NcGfxDriver`. The driver handles resource allocation and updates, shaders, targets, draw submission, state and readback. CMake can replace the GL implementation with `NOCTURNE_RENDERER_SOURCE`.
- [x] **Custom shaders:** `nc_load_shader(vs, fs)` (files and strings), uniform setters, `nc_begin_shader_mode` / `nc_end_shader_mode`, shader hot reload in debug builds.
- [x] **Render textures** (offscreen targets) with sampleable depth.
- [x] Window MSAA request and multisampled render textures with automatic color and depth resolve.
- [x] Anisotropic filtering, mipmaps, trilinear filtering and texture wrapping modes.
- [x] Raw compressed texture uploads (BC1/BC3, ETC2, ASTC 4×4) and cubemaps.
- [x] Premultiplied alpha, subtract and custom blend functions.
- [x] Depth test/write, window stencil masks, face culling and diagnostic wireframe mode.
- [x] Instanced mesh drawing with a fallback for older contexts.
- [x] Automatic mesh batching for 3D and particles. Compatible consecutive draws share an instanced submission on supported contexts.
- [x] Post-processing helpers (full-screen pass API) and a few shipped effects (bloom, FXAA, vignette, CRT).
- [x] Desktop window flags, resize and border controls, fullscreen monitor selection at native refresh, DPI queries, icons on X11/Windows, adaptive vsync and letterboxed virtual resolution.
- [ ] Validate fullscreen switching and high-DPI behavior on multiple physical displays.
- [x] **Native Vulkan, Metal and D3D11 backends** via `NOCTURNE_BACKEND`. Device creation, presentation, draw submission, shaders and readback live in `platform/gpu/`.
- [ ] Verify native output, resizing, readback and GPU performance on each target. Add sampleable native depth textures and depth resolve for MSAA.
- [x] Draw call, triangle and state-change counters (`nc_get_render_stats()`).

**Exit criteria:** a shader-based example (water, CRT, outline) and a render-texture example (minimap, mirror) run on every platform.

---

## Phase 5 — 3D assets, materials, animation

- [x] **glTF 2.0 and GLB** through `nc_load_model`. The loader handles triangle lists, strips and fans, node hierarchy and transforms, perspective and orthographic cameras, base-color factors and textures, and unlit materials. Images can be external, embedded in a buffer or encoded as base64 data URIs.
- [x] **Skeletal animation** with GPU skinning for up to 48 joints per skin and four influences per vertex. Translation, rotation and scale clips support step, linear and cubic spline sampling.
- [x] Clip queries, pose reset, blending, looping, crossfades and translation root motion through `NcModelPlayer`.
- [x] Animation state machines with input masks, minimum state times, clip completion and crossfades. Example 20 loads an embedded glTF scene and switches between hover and leap.
- [x] OBJ material groups and `.mtl` diffuse colors, opacity and diffuse texture maps (`Kd`, `d`, `Tr`, `map_Kd`).
- [x] IQM import (format v2 via `nc_load_model`, example 33, base pose only - animated playback is glTF-only). M3D support still open.

- [ ] **PBR materials** (metallic-roughness): [x] albedo, normal, ORM and emissive maps (glTF import + `nc_set_material_maps`, example 27), [x] image-based lighting with environment maps (`nc_set_ibl`, example 26); still open: native-backend sampling of maps/IBL/shadows (sokol shader regeneration).
- [ ] **Shadows on real GPUs.** OpenGL supports spot and single-face point passes (example 29), direct depth readback with `nc_read_shadow_depth()` (example 30), and one to four directional cascades in an atlas with hard transitions (example 31). Native backends decline spot, point and cascaded passes pending shader support. Resolve the example 29 failure below and confirm each light casts a visible shadow independently.

- [x] More lights than the fixed slots with light culling: 64 slots, 8 shaded per draw by contribution (GL + native, example 28). SSAO still open.
- [x] Perspective skybox using a cubemap.
- [x] Linear distance fog, heightmap mesh generation, camera-facing billboards and planar decals.
- [x] Runtime indexed mesh upload, same-size vertex updates, normal and tangent generation, local bounds and transformed bounding boxes.
- [x] Mesh level-of-detail generation and selection (grid-clustering decimation via `nc_mesh_decimate` + `nc_lod_pick`, example 34).
- [x] Frustum intersection queries for bounding boxes via `nc_bounds_in_frustum`.
- [ ] Optional scene graph helper with automatic visibility culling.
- [x] Add usage documentation, example assets and dedicated coverage for the model loader, animation and geometry APIs. (Done: tests/test_model.c with 152 checks, examples/assets fixtures, expanded 3D sections in docs/API.md.)

- [ ] Dynamic lights in 2D (normal-mapped sprites) for 2.5D games.

**Exit criteria:** load an animated, textured glTF character with PBR lighting and a shadow, in a single short example.

### Linux GPU validation (2026-12-20)

Tested on X11 with one 1920×1080 display, a GeForce GTX 1050 Ti and NVIDIA driver 550.163.01.

| Build | CTest programs passed | Observations |
|---|---:|---|
| Default OpenGL, GL 3.3 core, GLES 3 | 7/7 each | All three configurations passed the full suite. Shadow examples below used default OpenGL. |
| Vulkan with the NVIDIA ICD | 4/7 | Core (including resize), audio, gamepad and model passed. Failures covered stencil and mirrored wrapping in test_2d (3), skybox, lighting and instancing in test_3d (10), and shaders, render targets and MSAA in test_shader (22). |

All 35 Vulkan examples completed short startup runs. Example 32 showed the cube grid on both backends. At 800×520 with 5,000 cubes and eight lights, the smoothed frame time after 300 frames was 1.03 ms on OpenGL and 1.00 ms on Vulkan. These are single-run frame times including CPU work. Vulkan readback and rendering validation remain open.

OpenGL window captures showed visible scenes in examples 26, 29, 30 and 31. Example 35 restored the 400×300 viewport after each shadow pass and reported no GL errors.

- Examples 26, 30 and 31 passed their contrast checks. Example 30 read all three depth maps and example 31 reported occluders in all four cascades. Contrast alone cannot establish that the shadow caused the difference.
- Example 29 repeatedly reported **FAIL** with shadow RGB (15, 16, 26) and lit RGB (20, 22, 33). In a temporary probe at frame five, the pixels below the top 90 rows were identical with neither pass, either pass alone, or both enabled. The GL implementation reuses one depth map and selects the last pass's light. Check single-pass shading as well as pass ordering before closing this item.

---

## Phase 6 — 2D toolkit

- [x] **Sprite atlases** and sprite-sheet animation (`NcAnimation`, frame events, flip/loop/ping-pong).
- [ ] **Tilemaps:** Tiled (`.tmj`/`.tmx`) import, layers, animated tiles, auto culling, collisions from tile data.
- [x] CPU particle emitters with 2D sprite batching and GPU-instanced 3D billboards on supported hardware.
- [x] Editor-friendly particle preset import and export.
- [x] Nine-patch / slice sprites, repeating textures, rounded rectangles, gradients, bezier/spline lines, textured polygons.
- [x] UTF-8 decoding for drawing and measuring text, with custom codepoint sets baked by `nc_load_font_ex`.
- [ ] **Text:** full Unicode, public UTF-8 helpers, SDF and MSDF fonts, font fallback chains, text wrapping/alignment, rich text (color/size spans), optional HarfBuzz-style shaping for complex scripts (RTL/Arabic/Indic), emoji.
- [x] Pixel-perfect modes (integer scaling and nearest-neighbor virtual resolution in example 02).
- [x] Easing and tweening library, timers, simple coroutine-style sequences.
- [x] Camera helpers: shake, smooth follow, bounds, split-screen.

---

## Phase 7 — Audio

- [ ] More formats: tracker modules (XM, MOD), Opus; keep WAV/MP3/FLAC/OGG.
- [ ] **Mixer buses / groups** (music, sfx, voice) with per-bus volume, mute and effects.
- [ ] Built-in DSP effects: low/high-pass, reverb, delay, distortion, pitch shift; user-supplied processor callbacks.
- [ ] **3D spatial audio** (position, velocity/doppler, attenuation, listener tied to Camera3D).
- [ ] Raw audio streams (procedural/synth audio), recording from the microphone.
- [ ] Sound pooling and voice limiting/priorities, crossfade between music tracks, seamless loops with loop points.
- [ ] Audio device selection, hotplug handling, sample-rate/latency control.

---

## Phase 8 — Input and windowing

- [x] Mobile multitouch with stable contact IDs and primary touch mapped to the left mouse button.
- [ ] Gesture recognition (tap, drag, pinch, swipe, rotate) and desktop touchscreen input.
- [ ] Text input with UTF-8, IME support, clipboard, drag-and-drop files.
- [ ] **Action mapping layer:** bind named actions to keys, buttons, axes and gestures, with runtime rebinding and save/load (`nc_action_pressed("jump")`).
- [ ] **Gamepad mapping database** (SDL-style), rumble/haptics, gyro, battery, multi-controller local multiplayer helpers.
- [x] Cursor visibility and positioning through `nc_show_cursor` and `nc_set_mouse_position`.
- [ ] Captured or relative cursor mode, custom cursors and raw mouse motion.
- [ ] Input recording/replay (also used for automated tests).
- [ ] Multiple windows (tools/editors) as an optional feature.

---

## Phase 9 — Collision and physics

- [ ] 2D and 3D collision tests: point/rect/circle/box/sphere/capsule/triangle, ray and sweep queries.
- [ ] Spatial structures: uniform grid, quadtree, BVH, with query APIs.
- [ ] Mesh raycasts, picking, navigation helpers (A*, grid pathfinding, optional navmesh).
- [ ] **Optional physics module** (separate target, not forced on users): 2D rigid bodies first, 3D later.

---

## Phase 10 — Beyond raylib: game-level systems

This is where Nocturne goes past a graphics/input/audio library and gives FDGP games what raylib users have to build or hunt for themselves.

- [ ] **UI integration with FDK.** Nocturne already shares a family with the FDK C GUI toolkit, so provide an official bridge: draw FDK widgets inside a Nocturne frame with Nocturne input. Gives games menus, settings screens and in-game tools out of the box.
- [ ] **Debug overlay:** FPS/frametime graph, memory, draw calls, log console, cvar/command console, toggled with one key.
- [ ] **Built-in profiler** (CPU scopes + GPU timers) with a trace export (Chrome tracing format).
- [ ] **Asset system:** async/threaded loading, asset handles with reference counting, hot reload (textures, shaders, models, sounds), packed asset archives (`.ndp`) with compression and optional encryption, a command-line packer tool.
- [ ] **Save data and settings:** cross-platform per-user directories, a versioned key-value/struct serializer, config file helper.
- [ ] **Networking:** UDP sockets with reliability layer, client/server helpers, lobby abstraction (optional module).
- [ ] **Job system / threading helpers** and a simple thread-safe task queue for loading and simulation.
- [ ] **Optional ECS or scene module** (data-oriented, header-only, not required).
- [ ] **Scripting hook:** a small embeddable scripting option (e.g. Lua or a minimal bytecode VM) for modding, kept strictly optional.
- [ ] **Deterministic mode:** fixed timestep helper, seeded RNG, input replay. Enables rollback netcode and reproducible bug reports.
- [ ] **Memory:** allocator hooks (`nc_set_allocator`), arena/frame allocators, leak reporting in debug builds.
- [ ] Platform services behind a clean interface: achievements, cloud saves, Steam integration module.
- [ ] Crash handler that writes a log + minidump-style report.

---

## Phase 11 — Docs, tooling, ecosystem

raylib's biggest lead is not code, it is a decade of community. This phase is how to close that gap deliberately.

- [ ] **Docs site** with a searchable API reference generated from the header comments, a cheatsheet (one page, every function), and a "learn Nocturne" tutorial series.
- [x] Browser playground with a generated manifest for the numbered examples.
- [ ] **100+ examples** organized by category, each runnable in the browser (web build), plus full small sample games (platformer, top-down shooter, 3D first-person).
- [ ] Project templates and a `nocturne-new` command to scaffold a game (CMake, Makefile, web and mobile targets).
- [ ] **Bindings**: C++ (thin header), Rust, Zig, Python, C#, Lua. Generate them from a machine-readable API description (`nocturne.json`) produced from the header.
- [ ] Packaging: vcpkg, Conan, Homebrew, AUR, Debian/Ubuntu, Nix, Arch.
- [ ] Editor and tooling: debugger-friendly pretty-printers, `.clang-format`, a VS Code / CLion setup guide, a model/asset viewer example.
- [ ] Public **benchmark suite** (sprite throughput, particle count, draw calls, load times, binary size) with results published per release and compared against raylib.
- [ ] Community: Discord/discussions, showcase page for games built with Nocturne, a "good first issue" backlog.
- [ ] Performance and size budgets enforced in CI (e.g. hello-window binary size, startup time, frame time of benchmark scenes).

---

## Targets: what "better than raylib" means

Claims have to be measurable.

| Area | raylib today | Nocturne target |
|---|---|---|
| Platforms | desktop, web, Android, Pi/DRM | all of that, plus Wayland, iOS and a software renderer, all in CI |
| Renderer | OpenGL family | GL/GLES/WebGL2 plus Vulkan, Metal, D3D11 backends |
| Models | OBJ, glTF, IQM, VOX, M3D | glTF 2.0 (skinned) + OBJ + IQM, PBR and shadows built in |
| Shaders | yes | yes, with hot reload and a post-processing API |
| Audio | multi-format, streams, effects hooks | the same, plus mixer buses, built-in DSP and 3D spatial audio |
| UI | optional raygui | FDK integration, debug overlay, console |
| Tests | few automated | Aim for 1,000+ including pixel-verified rendering on every platform |
| Safety | C, manual care | no-crash-on-bad-input guarantee, sanitizers in CI, fuzzing for file loaders |
| Tooling | examples, cheatsheet | profiler, asset packer, hot reload, deterministic replay |
| Docs | cheatsheet, examples, wiki | generated reference, tutorials, 100+ examples, web playground |
| Bindings | 70+ community bindings | generated bindings for the top 6 languages |
| Community / maturity | very large | built through FDGP games, showcase and docs (this takes time) |

---

## Suggested order

1. **Phase 2** (license, CI, releases). Cheap and blocks everything else. — Done.
2. **Phase 3** — Verify Windows graphics, Raspberry Pi scanout and mobile deployment on devices.
3. **Phase 4** — Validate multi-display behavior and implement additional native graphics drivers.
4. **Phases 5 and 6** — Build on model loading and animation with PBR, shadows and a character example. Tiled maps and advanced text remain the main 2D gaps.

5. **Phases 7–9** (audio, input, collision).
6. **Phase 10** (FDK bridge, debug tools, asset system) as the main differentiators.
7. **Phase 11** continuously; docs and examples ship with each phase, not after.
8. **1.0** once FDGP games ship on Nocturne.

---

## Risks

- **Scope.** This list is years of work. A single maintainer cannot deliver all of it quickly, so FDGP games decide what gets built first, and optional modules (physics, networking, scripting) stay optional.
- **Ecosystem gap.** raylib's community, bindings and tutorials come from time, not code. Examples, docs and the web playground are the way to close it.
- **Multiple backends.** Vulkan/Metal/D3D multiply testing cost. Do them only after the GL/GLES/WebGL2 backend is stable and the abstraction layer has survived the shader and render-texture work.
- **Breaking changes** before 1.0 will hurt FDGP games already migrated. Track them in the changelog and keep the compat layer working.
