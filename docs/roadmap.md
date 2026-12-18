# Nocturne Roadmap

**Mission:** Nocturne becomes the engine behind every Faded Dream Games Project (FDGP) game, and the best small C game library available: smaller, faster, safer, better tested and better documented than raylib, on every platform FDGP ships to.

This roadmap starts from where the code is today (the Foundation phase: ~6,900 lines of C99, 14 examples, 127 tests) and lists what has to exist for that to be true.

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

**Exit criteria:** a stranger can clone, build and run all examples on Linux, with a license, in under 2 minutes. — Met; the CI install job performs exactly this round-trip on every push.

---

## Phase 3 — Platforms

raylib runs on desktop, web, mobile and Raspberry Pi. FDGP games need the same reach.

- [ ] **Windows** (MinGW and MSVC): GLFW Win32 config, WGL loader path, CI build. (MinGW cross-compile via `make windows` and its CI job are done; MSVC pending.)
- [x] **macOS** (Intel + Apple Silicon): Cocoa/NSGL, core-profile GL. Plan the Metal path (see Phase 4) because Apple's GL is deprecated. (Done: Cocoa/NSGL via GLFW's Objective-C sources, auto-detected by `make`; CI runs the full test suite on Apple Silicon plus a universal arm64 + x86_64 build check; releases ship a universal artifact. The legacy 2.1-class context covers everything the engine uses, so no core-profile work was needed; Metal stays a Phase 4+ item.)
- [x] **Linux Wayland** (GLFW Wayland backend alongside X11) and a runtime choice between them. (Done: one library carries both backends, GLFW selects at init from the session, and the engine logs the active one; the Wayland protocol bindings are pre-generated in the vendored tree. CI runs the whole test suite against headless weston with `DISPLAY` unset, so the Wayland path itself — not XWayland — is what gets tested. Compositors without input support were fixed in the vendored GLFW: weston's headless backend advertises no seat.)
- [x] **Web** via Emscripten (WebGL2 + WebAudio): the single biggest reach feature. Includes an in-browser example playground. (Done: `make web` builds every example plus the playground; input, audio, custom shaders and render textures all work in the browser; CI builds it on every push.)
- [ ] **Raspberry Pi / ARM Linux** via GLES 3 (and DRM/KMS without a window system for kiosks and handhelds).
- [ ] **Android** (NativeActivity, GLES 3, touch, lifecycle pause/resume).
- [ ] **iOS** (Metal backend, touch, lifecycle).
- [x] Cross-compile recipes for Linux→Windows (MinGW) and CI-built release artifacts for all targets. (Done: the release workflow attaches Linux, Windows (MinGW), macOS universal and web-playground artifacts to every tagged release, all mirroring steps CI already runs on every push.)
- [x] **Software renderer fallback** so games run with no GPU/driver (VMs, CI, old hardware). Also used for deterministic rendering tests. (Done: Mesa's llvmpipe software rasterizer runs the entire engine — the full test suite in CI executes under Xvfb with no GPU, the renderer is logged at window open, and the pixel-readback render tests are deterministic there; documented in `docs/API.md`. A bundled custom CPU rasterizer was judged out of scope: it would duplicate what llvmpipe already provides.)

**Exit criteria:** every example builds and runs on Linux, Windows, macOS and the web, with CI proof.

---

## Phase 4 — Renderer core and shaders

The first items are done — custom shaders, render textures and render statistics. The rest of this phase is what raylib still exposes that Nocturne does not.

- [ ] **Renderer backend abstraction** (`nc_gfx_*` internal layer). GL 3.3 core, GLES 3 and WebGL2 first. Leave room for Vulkan, Metal and D3D11 later.
- [x] **Custom shaders:** `nc_load_shader(vs, fs)` (files and strings), uniform setters, `nc_begin_shader_mode` / `nc_end_shader_mode`, shader hot reload in debug builds.
- [x] **Render textures** (offscreen targets) with sampleable depth.
- [ ] MSAA (including render-texture resolve), anisotropic filtering, mipmaps, texture wrapping modes, compressed textures (BC/ETC/ASTC), cubemaps.
- [ ] More blend modes (premultiplied alpha, subtract, custom blend functions), depth/stencil/cull controls, wireframe mode.
- [ ] **Instanced drawing** and mesh batching for 3D and particles.
- [ ] Post-processing helpers (full-screen pass API) and a few shipped effects (bloom, FXAA, vignette, CRT).
- [ ] Window features: resizable/fullscreen/borderless toggle, multiple monitors, DPI scaling, window icon, `NC_FLAG_*` configuration, high-refresh and adaptive vsync, letterboxed virtual resolution.
- [ ] **Vulkan, Metal and D3D11 backends** (beyond raylib's scope): better performance and first-class support on Apple and Windows.
- [x] Draw call, triangle and state-change counters (`nc_get_render_stats()`).

**Exit criteria:** a shader-based example (water, CRT, outline) and a render-texture example (minimap, mirror) run on every platform.

---

## Phase 5 — 3D assets, materials, animation

- [ ] **glTF 2.0 / GLB loader** (meshes, materials, textures, node hierarchy, cameras). This is the modern interchange format and the main 3D gap today.
- [ ] **Skeletal animation:** skinning (GPU), animation clips, blending, state machines, root motion.
- [ ] OBJ `.mtl` material support, IQM and optionally M3D.
- [ ] **PBR materials** (metallic-roughness): albedo, normal, ORM, emissive maps; image-based lighting with environment maps.
- [ ] **Shadows:** directional cascaded shadow maps, spot/point shadows.
- [ ] More lights than the current fixed slots, light culling, SSAO.
- [ ] Skybox/cubemap, fog, heightmaps/terrain, billboards, decals.
- [ ] Mesh tools: tangent generation, normals, LODs, bounding boxes, mesh upload/update at runtime.
- [ ] Frustum culling and a simple scene graph helper (optional layer, not required to draw).
- [ ] Dynamic lights in 2D (normal-mapped sprites) for 2.5D games.

**Exit criteria:** load an animated, textured glTF character with PBR lighting and a shadow, in a single short example.

---

## Phase 6 — 2D toolkit

- [ ] **Sprite atlases** and sprite-sheet animation (`NcAnimation`, frame events, flip/loop/ping-pong).
- [ ] **Tilemaps:** Tiled (`.tmj`/`.tmx`) import, layers, animated tiles, auto culling, collisions from tile data.
- [ ] **Particle system** (CPU and GPU instanced) with an editor-friendly data format.
- [ ] Nine-patch / slice sprites, repeating textures, rounded rectangles, gradients, bezier/spline lines, textured polygons.
- [ ] **Text:** full Unicode, UTF-8 helpers, SDF and MSDF fonts, font fallback chains, text wrapping/alignment, rich text (color/size spans), optional HarfBuzz-style shaping for complex scripts (RTL/Arabic/Indic), emoji.
- [ ] Pixel-perfect modes (integer scaling, nearest-neighbor virtual resolution).
- [ ] Easing and tweening library, timers, simple coroutine-style sequences.
- [ ] Camera helpers: shake, smooth follow, bounds, split-screen.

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

- [ ] **Touch and gestures** (tap, drag, pinch, swipe, rotate) on mobile and touch screens.
- [ ] Text input with UTF-8, IME support, clipboard, drag-and-drop files.
- [ ] **Action mapping layer:** bind named actions to keys, buttons, axes and gestures, with runtime rebinding and save/load (`nc_action_pressed("jump")`).
- [ ] **Gamepad mapping database** (SDL-style), rumble/haptics, gyro, battery, multi-controller local multiplayer helpers.
- [ ] Cursor modes (hidden, captured/relative for FPS cameras, custom cursors), raw mouse motion.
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
| Tests | few automated | 167 now, aim for 1,000+ including pixel-verified rendering on every platform |
| Safety | C, manual care | no-crash-on-bad-input guarantee, sanitizers in CI, fuzzing for file loaders |
| Tooling | examples, cheatsheet | profiler, asset packer, hot reload, deterministic replay |
| Docs | cheatsheet, examples, wiki | generated reference, tutorials, 100+ examples, web playground |
| Bindings | 70+ community bindings | generated bindings for the top 6 languages |
| Community / maturity | very large | built through FDGP games, showcase and docs (this takes time) |

---

## Suggested order

1. **Phase 2** (license, CI, releases). Cheap and blocks everything else. — Done.
2. **Phase 3** (Windows, macOS, web first). Reach for FDGP games. — Windows (MinGW), web (Emscripten/WebGL2), macOS (Cocoa/NSGL), Linux X11+Wayland, software rendering and release artifacts for all targets are done and in CI; mobile remains.
3. **Phase 4** (shaders and render textures). Largest technical gap vs raylib. — Started: custom shaders, render textures and render stats are in.
4. **Phase 5 + 6** (glTF/animation, tilemaps/particles/atlases) as FDGP games demand them.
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
