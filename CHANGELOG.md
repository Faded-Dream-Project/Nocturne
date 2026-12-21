# Changelog

All notable changes to Nocturne are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versioning is
[Semantic Versioning](https://semver.org/) as exposed by the
`NC_VERSION_*` macros in `nocturne.h`.

Before 1.0 the API may change freely; breaking changes are listed here
explicitly so FDGP games can migrate in small steps.

## [Unreleased]

### Added

- **[Collision and navigation](docs/API.md#collision-and-navigation).**
  2D and 3D overlap tests, sweeps, picking, indexed mesh rays, uniform grid,
  quadtree, BVH and A* routes on graphs, grids and triangle navmeshes.
  Example 40 compares direct and routed movement. The optional
  `nocturne_physics` library adds 2D rigid disks and static walls.

- **[Input and windowing](docs/API.md#input).** Named actions with saved
  bindings, gestures, Windows and X11 touch, UTF-8 text, IME commits,
  clipboard, file drops, cursor capture, raw motion and custom cursors.
  Example 39 records and replays input. Gamepads support mapping updates
  and player assignments. Optional SDL3 adds rumble, gyro, battery status
  and independent tool windows.

- **Playback and capture.** Optional native XM/MOD and Opus decoders,
  procedural stereo streams, mono microphone callbacks, device selection,
  hotplug polling and configurable sample rate and period size.
- **Spatial audio and mixing.** Camera3D listeners, moving sources with
  Doppler and attenuation, voice limits and priorities, music crossfades,
  loop points, and bus pitch shift, distortion, delay and reverb. See the
  [audio guide](docs/API.md#audio) for dependencies and callback lifetimes.
- **Mixer buses.** `NcBus` groups voices into `NC_BUS_SFX`, `NC_BUS_MUSIC`
  and `NC_BUS_VOICE`; `nc_set_bus` sets per-bus volume (0..4), mute and an
  optional user processor that runs on the audio thread, `nc_bus_peak`
  returns and resets the post-volume peak for meters, and `nc_route_sound` /
  `nc_route_music` move loaded handles between buses. Sounds start on SFX
  and music streams on MUSIC. All calls are safe before `nc_init_audio()`
  and for invalid handles. Example 38 and `tests/test_audio.c` cover the API.
- **Built-in bus filters.** `NcBusSettings.filter` adds a second-order
  `NC_BUS_FILTER_LOWPASS` or `NC_BUS_FILTER_HIGHPASS` with `cutoff`
  (20..20000 Hz) and `q` (0.1..10) to any mixer bus, using miniaudio's
  biquads. Cutoff and q are validated by `nc_set_bus` (`NC_BUS_FILTER_NONE`
  disables the filter and ignores them), cutoff is clamped below the engine
  Nyquist limit, and live changes reinitialize coefficients without
  reallocating. The filter runs before the user processor and feeds the
  existing volume, mute and peak stage. Example 38 sweeps SFX cutoff live;
  `tests/test_audio.c` measures 100 Hz vs 8 kHz through 1 kHz low-pass and
  high-pass filters plus Q resonance.

### Fixed

- **Audio init could discard a healthy idle device.** The 100 ms liveness
  probe watched the engine's global clock, which only advances once a
  sound or bus node produces frames, so a started device with nothing
  playing looked dead and Nocturne fell back to the silent null backend
  even when real audio was available. Init now counts `onProcess`
  callbacks fired by the device thread, which run even while the graph is
  idle; zombie devices that never invoke the callback are still replaced
  by the null backend.
- **Overlapping sound copies shared one playback cursor.** Every voice of
  an `NcSound` read the same `ma_audio_buffer`, so starting (or seeking) one
  overlapping copy rewound the others. Each voice now owns its buffer over
  the shared decoded PCM, so each has an independent cursor. A gated sound
  (silence then tone) in `tests/test_audio.c` checks the second voice no
  longer rewinds the first.
- **Stale sound/music handles are checked against the registry.** Play,
  stop, setters, unload and routing now ignore a handle that was already
  unloaded or never loaded instead of dereferencing freed memory. PCM loads
  also reject absurd channel counts and allocation-size overflow, and the
  sound decoder rejects a zero-channel or overflowing length.
- **Example rendering and startup.** OpenGL shadow casters now sample
  their own material instead of stale HUD alpha. OpenGL and native renderers
  share camera-relative cascade fitting. Examples 30 and 31 present the HUD
  and scene together and no longer read depth maps every frame. Example 26
  uses the same animated pose for the shadow and visible geometry.
- **IQM and mesh LOD.** Example 33 loads both parts of a standard IQM v2
  model. Example 34 selects all three detail levels. Both paths release
  their mesh ownership records. Desktop builds package example assets so
  examples 21, 33, 36 and 37 also work outside the project root.
- **Blank frame after any shadow pass on real GPUs.** The depth-only
  shadow framebuffer never switched the color draw buffer away from
  GL_BACK (an incomplete FBO on real drivers without a color
  attachment), and the drawing viewport was never restored from the
  2048x2048 shadow map size after the pass - every later draw in the
  frame (3D scene AND 2D HUD) landed in a clipped corner of a huge
  viewport, which read as "background color only". Fixed: the shadow FBO
  sets `glDrawBuffer/glReadBuffer(GL_NONE)` while bound (and its
  completeness check now runs in that state, covering
  FRAMEBUFFER_INCOMPLETE_DRAW_BUFFER); `nc_end_shadow_pass` restores
  the drawing target, its color draw buffer AND the viewport; the
  shadow depth texture is unbound from sampler unit 2 during the pass
  (feedback-loop guard) and re-bound after; nc__resolve_target no
  longer silently skips the restore when there is no MSAA target.
  Reproduced and verified by pixel readback on llvmpipe: the lit scene
  + HUD now render identically with and without a shadow pass, for all
  four pass types. Still awaiting real-GPU confirmation by the tester
  (example 35 prints the GL state trail).

### Engine (0.3.0 track)

- **Native: shadow pass left the window pass open (blank frames after
  shadows).** `native_begin_shadow_pass` flushed the mesh batch but never
  ended the open color pass, so sokol opened the depth-only pass on top of
  it while the engine still believed the color pass was live; every draw
  after the shadow pass recorded into an already-ended pass and produced
  nothing. The fix ends the current pass before the depth-only one. With
  this the native backends (D3D11/Vulkan/Metal) render lit scenes after a
  directional shadow pass; the shadow-example assertions PASS on Mesa
  lavapipe for 26/30/31, and 29 correctly declines its spot/point passes
  (per-light selection is still GL-only).

- **GL shadows actually recorded light-space depth (major fix).** Every
  shadow pass set `renderer3d.viewproj` to the light matrix but never
  re-uploaded the `uViewProj` uniform, so the depth map recorded the
  MAIN CAMERA's depth image instead of the light's. This is what the
  real-GPU retest saw: identical occluder counts (1907 rows of 2048) for
  different projections (all projections produced the same camera-depth
  silhouette), depth values crushed at ~0.99, shadows that never visibly
  darkened, and example 26's receiver blowing out to white. The uniform
  is now uploaded at every pass begin and cascade advance. Verified by
  pixel-probing: directional maps now show true ortho depths (~0.5 for
  ground 16 units from the light), spot/point passes produce distinct
  perspective depth bands, and a box-over-plane scene shows a visible
  displaced shadow on the ground grid.
- **Shadow lookup matrix biased on all axes.** `bias_light_matrix` only
  remapped z; the shader then used NDC x (-1..1) directly as a texture
  coordinate, so the left half of the view never matched a shadow and
  the right half sampled mirrored texels. All of x, y, z now map to
  0..1 (the perspective spot/point path built the same matrix inline and
  is fixed the same way).
- **Perspective shadow near plane scales with range.** A fixed 0.05
  near plane over a 12-unit range crushed all depths into the top ~1%
  of the range; the near plane is now range/20.
- **Shadow examples 26/29/30/31 reworked for visible verification.** Each
  has a neutral gray receiver plane and an end-of-frame pixel assertion
  that reads a shadowed and a lit ground pixel and prints
  `EXnn shadow=(r,g,b) lit=(r,g,b) PASS/FAIL`. All four PASS on llvmpipe
  (software GL). Example 26's IBL strength dropped from 0.6 to 0.25 (the
  white ground under the white-ish sun and IBL clipped to white, hiding
  the shadow) and its ground is now gray; example 30's occluder metric
  counts texels under 0.98 (the old 0.999 threshold counted the crushed
  near-1.0 band) and its main view shows the sphere's shadow on a gray
  ground.

- **Native resource-table initialization (fixes example 21 double-free).**
  The GL device open called `nc__res_init()` but the native renderer never
  did, so every stale-handle token minted to 0 — which the unload guards
  treat as a trusted hand-built handle. Result: on D3D11/Vulkan/Metal a
  double `nc_unload_model` dereferenced freed memory (glibc double-free
  abort in example 21); GL was clean only because its table was live.
  `native_init()` now initializes the resource table.
- **IQM loader bounds.** A malformed IQM file could declare per-mesh
  vertex/triangle ranges wider than the file-wide arrays; the loops read
  past the buffer (ASan heap-buffer-overflow in example 33 under the new
  lavapipe+ASan sweep). Ranges are clamped to the header totals.
- **Native stream pool grows on demand.** The per-frame scratch pool for
  batched vertex uploads was a fixed 2048 buffers; `nc_draw_scene_atlas`
  legitimately needs thousands per frame (one vertex+index upload per
  visible entry), which exhausted the pool and spammed "Frame exceeded
  the GPU stream pool" (example 23). The pool now grows geometrically
  (hard cap 2^20), matching GL which never had a cap.
- **All 35 examples verified clean under ASan on lavapipe** (software
  Vulkan): zero sanitizer reports, zero GPU log errors, zero pool errors.

- **Readable sokol diagnostics + four latent native bugs fixed.** Native
  builds now compile the GPU sources with SOKOL_DEBUG, so the sokol_gfx
  logger passes real message text (the old "GPU N: see sokol_gfx.h"
  placeholder is gone) and the harmless "D3D11 Feature Level 0" warning
  is suppressed. The readable log immediately surfaced four genuine bugs,
  all fixed and verified on a software-Vulkan (lavapipe) run of every
  example: the draw shader's sampler slots 1-5 were left unbound on the
  screen blit and 2D draws (a validation error and undefined sampling on
  D3D11/Vulkan); the shadow pass reused its sampled depth view as the
  depth-stencil attachment (sokol requires a dedicated view); the
  custom-shader patch overwrote the ORM texture-sampler pair (leaving a
  sampler unreferenced) and used colliding SPIR-V binding numbers. All
  35 examples now run clean (zero GPU log errors) on lavapipe except a
  model double-free in example 21 that is documented below and remains
  open.
- **Native renderer lighting parity (GL semantics).** Three energy
  differences between the GL shader and `platform/gpu/draw.glsl` made
  native-rendered scenes (D3D11/Vulkan/Metal) wrong in ways the tester
  saw as "flat white spheres" in example 13: the native shader used the
  ambient color at full intensity (the GL path scales by the ambient
  alpha - with a 255-ambient set at 30/255 everything rendered
  full-bright white), used a linear point-light falloff where GL uses
  the squared falloff, and ignored the light color's alpha channel
  (intensity). All three now match the GL path; `draw.glsl.h`
  regenerated with the documented shdc script. Verified by building the
  Vulkan backend against Mesa's lavapipe (software Vulkan) in the
  sandbox and running the engine headless.
- **Native (Vulkan) screenshot readback fixed.** `nc_device_read`
  recorded the copy into the frame's command buffer, which is invalid
  after `sg_commit` - post-swap screenshots aborted with a Vulkan
  validation error. It now allocates its own command buffer from
  sokol's pool, submits the barrier+copy, and waits. (First-frame
  mid-frame reads still return the last committed frame's content; the
  engine renders through an offscreen target either way.)

- **Windows binaries no longer need MinGW runtime DLLs.** The
  executables' link rules now force `-static -static-libgcc` on Windows
  (repeated after the caller's LDFLAGS, so an override cannot drop
  them), and CMake MinGW builds pass the same flags through
  add_link_options. A dynamically linked build pulled
  `libwinpthread-1.dll` (0xC0000135 on machines without the MinGW
  runtime) - reproduced locally and verified fixed for both the win32
  and posix thread models. CI now runs `objdump -p` over every built
  Windows binary and fails the job if any non-system DLL appears.
- **Portable post-swap screenshot reads.** Screen readbacks
  (`nc_load_image_from_screen`, `nc_read_screen_pixel`) now read the
  front buffer after the swap and fall back to the back buffer when the
  front read comes back empty: Windows Mesa keeps the presented frame
  in the front buffer, X11 Mesa in the back. This is what made the
  first Windows-native CI run fail every pixel check.
- **A real Windows test job.** `windows-native` (GitHub-hosted
  windows-latest): MSYS2 MinGW builds the suite, Mesa's llvmpipe
  `opengl32.dll` is dropped next to the binaries as the GL driver, and
  the full test suite runs - the first time tests execute on Windows in
  CI (tests/run_tests.sh gained a Windows branch: GLFW/Win32 opens
  windows directly, no DISPLAY needed).

- **Mesh level-of-detail.** `nc_mesh_decimate` builds LOD meshes from
  CPU-side source arrays via grid clustering (snap-to-cell, weld
  duplicates, drop degenerate triangles); `nc_lod_pick` selects between
  two levels by camera distance. Example 34: a 48-segment sphere at
  2401 / 200 / 11 vertices with a distance-based switch.

- **IQM import.** `nc_load_model` accepts `.iqm` (Inter-Quake Model
  format v2): header/vertex-array/triangle parsing, one engine mesh per
  IQM mesh, positions + UVs + normals onto the vertex layout. Skins are
  read but animated playback stays glTF-only, so IQM draws in the base
  pose. Example 33: a two-mesh test asset rotating under a lamp; a
  checked-in `examples/assets/test.iqm` exercises the parser.

- **Job poll contention guard.** `nc_poll_jobs()` batch-drains up to 64
  completions per lock acquisition instead of locking once per callback,
  so a burst of results can no longer starve the workers' done-queue
  pushes while a frame runs callbacks.
- **Sanitizer pass (manual, not a suite).** TSan and ASan+UBSan runs of
  examples 21, 23, 24, 26-29 plus a 200-job probe: found and fixed a
  real heap-use-after-free - `nc_draw_model`/`nc_draw_model_ex` now
  decline stale (already-unloaded) model handles with a warning like
  `nc_unload_model` does - and a data race in example 24 itself
  (worker-side counter; now counts in the completion callback on the
  main thread). Everything else came back clean.
- **Light-culling benchmark.** Example 32 measures 5000 instanced cubes
  through `nc_draw_scene` with 8/32/64 enabled lights. Measured on this
  sandbox (llvmpipe): ~65-67 ms per frame in all three settings - the
  per-frame selection (64-slot pass + insertion sort of the point
  lights) costs microseconds and is not worth caching.

- **Cascaded shadow maps.** `nc_begin_cascaded_shadow_pass` records 1..4
  directional cascades into one depth atlas, each fitted to a slice of
  the camera's view depth (split fractions ^1.5), tiles advanced with
  `nc_next_shadow_cascade()`. The fragment's view depth (a new varying)
  picks the tightest cascade at shade time; transitions are hard, no
  blend. splits = 1 reproduces the classic single-cascade response
  exactly. Example 31 shows four pillars across four cascades with an
  atlas readback per tile. GL only; native backends decline with a
  warning.

- **Shadow verification by depth readback.** `nc_read_shadow_depth()` and
  `nc_shadow_map_size()` read the last shadow pass's depth map straight
  from its texture, giving a readback path that does not depend on
  framebuffer reads (unreliable after mid-frame FBO rebinds on llvmpipe).
  Example 30 records directional, spot and point passes and prints
  occluder coverage per pass; it proves the maps record geometry but not
  the lit frame's darkening. Native backends decline the query (no CPU
  readback path for the sokol depth attachment yet).

- **Spot lights and spot/point shadows.** `NcLight` gains `NC_LIGHT_SPOT`
  with a half-angle cone (`nc_make_spot_light`), shaded smoothly in the
  GL pipeline. `nc_begin_spot_shadow_pass` records a perspective depth map
  of the cone; `nc_begin_point_shadow_pass` records one face of a point
  light. The recorded map applies to the matching enabled light via
  per-light shadow flags. Native backends accept the calls but decline
  with one warning (GL-only until the sokol shader gains per-light
  shadow selection). Example 29 demonstrates both passes.

- **More than eight lights with culling.** `NC_MAX_LIGHTS` is 64 slots;
  the shader shades the `NC_LIGHT_BATCH` (8) most relevant lights per
  draw - enabled directionals first in slot order, then point lights by
  contribution score - on both the GL and native paths.
  `nc_light_count()` reports the enabled total. With eight or fewer
  lights the response is unchanged. Example 28: a nine-lamp ring plus
  the sun, orbiting camera.

- **Native shader pipeline restored.** `platform/gpu/draw.glsl` is
  compiled to the committed `draw.glsl.h` by sokol-shdc (built from
  source; see docs/native-shaders.md) with new variants: PBR material
  factors, normal/ORM/emissive maps on views 3/4/5, IBL strength and a
  depth-only directional shadow pass. `renderer.c` now uploads the
  material state and samples the maps/shadow, replacing the
  accepted-but-unsampled stubs: the native backends shade PBR maps, IBL
  (flat ambient tint) and a directional shadow (plain depth compare).
  CONTRIBUTING gains the same-commit regeneration rule.

- **Native backend repair.** The five driver ops added with the PBR work
  broke every native backend (shared `platform/gpu/renderer.c`).
  `buffer_storage` is real (full-capacity allocation, staged initial
  upload); `set_material`/`set_material_maps`/`set_ibl` validate and
  store state; the shadow pair is an honest stub (begin returns false
  with a one-time warning, end no-ops) until the sokol shader is
  regenerated. A new completeness guard (extern decls + an
  `nc__native_ops[]` witness) makes a missing op fail at compile or at
  any executable link, and CONTRIBUTING.md documents the rule.
- **Resource-table leak fix** (found by CI's ASan job): slot kinds and
  public kind tags collided numerically, so live mesh slots read as
  inactive and were overwritten, orphaning their owner records. Tags now
  match the internal values; `nc__res_shutdown` frees leftover records.
- **PBR texture maps.** `nc_set_material_maps` + `NcMaterialMaps`
  (normal, ORM: occlusion/roughness/metallic, emissive + factor), bound
  on texture units 3/4/5; the glTF loader imports them per material and
  applies them per part. Example 27 loads an embedded glTF with all four
  maps and toggles them at runtime.

- **Generation-counter resource handles.** `NcMesh`, `NcTexture` and
  `NcModel` carry an index+generation token validated against a shared,
  mutex-guarded slot table (`src/nc_resource.c`, grows dynamically - the
  fixed 64-slot model registry is gone). A stale or double-unloaded handle
  logs a warning and no-ops instead of touching freed memory. Tables are
  thread-safe; the threading choice is documented in the module header.
- **Resizable mesh updates.** `nc_resize_mesh` replaces vertex/index data
  of a different size on one mesh handle; GPU buffers grow geometrically
  (new `buffer_storage` driver op) and are reused when data fits, bounds
  recomputed. Made for voxel chunks rebuilt each frame.
- **Many-mesh scene path.** `nc_draw_scene` (NcMeshDraw array) culls
  against the camera frustum plus an optional distance cutoff and buckets
  survivors by mesh/texture/tint for instanced submission;
  `nc_draw_scene_atlas` remaps CPU-side vertex UVs into atlas tiles.
- **Worker job system.** `nc_run_job`/`nc_poll_jobs`/`nc_wait_jobs` with
  a cores-1 thread pool (src/nc_jobs.c); completions run on the main
  thread so GPU uploads stay on the render thread; clean join at close.
  Web build runs jobs inline.
- **Voxel helpers.** `nc_ray_vs_aabb` (slab method), `nc_ray_voxel`
  (Amanatides & Woo DDA over a `solid` callback), `nc_sweep_aabb`
  (axis-separated first-person movement resolution). Pure math, no
  window needed.
- **PBR lighting, IBL and directional shadows.** The 3D shader gains
  Cook-Torrance GGX specular, glTF metallic/roughness factors
  (`nc_set_material`, per-part from the loader), an optional IBL cubemap
  (`nc_set_ibl`) and a directional shadow cascade
  (`nc_begin_shadow_pass`/`nc_end_shadow_pass`, depth-only framebuffer).
  Defaults keep the previous lighting response (existing pixel tests
  unchanged).
- Smoke examples 21-26: stale handles, per-frame mesh resize, 5000-mesh
  culled scene + atlas quads, 1000 jobs, voxel raycast/sweep, animated
  glTF with PBR + shadow.


### Model coverage (Phase 5)

- New test suite `tests/test_model.c` (152 checks): glTF and GLB loading
  from memory and from files (structure, cameras, bind poses, sampling,
  looping, clamping, NaN/garbage rejection), the OBJ/MTL loader (material
  groups, Kd colors, per-mesh textures), the animation player (advance,
  loop wrap, one-shot finish, crossfades, root-motion extraction) and the
  state machine (required/forbidden bits, minimum times, on_finish), plus
  mesh upload/update/bounds/frustum and normal/tangent generation.
  Rendering is verified by pixel readback, pose math by node transforms.
- Fix a crash when `nc_unload_model` is called twice on the same glTF or
  OBJ model (a stale handle re-dereferenced freed scene and mesh arrays).
  Loaded models are now tracked in a small live-model registry; a repeat
  unload logs a warning and does nothing. This restores the documented
  "safe to call twice" rule for real models, not just empty ones.
- Example assets `examples/assets/` (quad_strip.gltf/.glb, pyramid.obj
  plus pyramid.mtl) with a README; the test suite loads each of them.


### Native graphics and animation

- Select Vulkan, Metal or D3D11 with CMake. Ship generated native shaders
  for rendering, skinning, skyboxes, post-processing and example 15.
- Use a process handle for GLES symbol lookup on iOS with strict POSIX headers.
- Load self-contained glTF and GLB models from memory and drive animation
  transitions with input flags, timing and clip completion in example 20.

### Builds

- Group generated files under `build/` by platform. On Linux, `make` also
  builds Windows examples when MinGW is available.
- Name APKs by game and ABI and preserve the Android debug key across clean builds.

### Native platforms and renderer interface

- Android NativeActivity host and APK packaging, an iOS UIKit host with
  EAGL or optional ANGLE Metal, and a DRM/KMS host for direct Linux output.
- Touch contact queries, game-thread lifecycle callbacks, audio suspension
  and a portable touch example.
- Replaceable graphics dispatch for resources, targets, state and draw
  submission. Shader uniform changes flush pending draws, and the 3D grid
  contributes to render statistics.

### Added (Phases 4 and 6)

- Editable particle presets, with save and reload controls in example 17.
- Timers, easing curves, tweens and sequences with completion callbacks.
- Clipped 2D camera views, smooth follow, rotated bounds, shake and world
  projection. Adjacent clips now share pixel edges at fractional DPI.
- Sprite sheets and named atlases with frame events, mirrored drawing,
  nine-patch panels and cropped texture tiling. Example 18 combines sprite
  animation with two camera views and a timed flight path.

- Automatic instancing for consecutive compatible 3D meshes, primitives,
  billboards and decals, preserving submission order.
- Fixed-capacity particle emitters with seeded velocity variation, acceleration,
  continuous emission and bursts. Example 17 uses both 2D and 3D rendering.

### Added (Phase 4 — renderer core and shaders)

- Instanced mesh draws, depth and face culling controls, window stencil
  masks, diagnostic wireframe rendering and fullscreen effects.
- Raw BC1, BC3, ETC2 and ASTC 4×4 uploads, cubemap sampling and skyboxes.
- Optional OpenGL 3.3 core and EGL/GLES 3 contexts share the shader
  translator with WebGL2. The compatibility context remains the default.
- Multisampled targets resolve color and depth on readback and presentation.
- Texture wrapping, mipmaps, trilinear and anisotropic filtering, premultiplied
  and subtractive blending, and custom blend equations.
- Window flags, fullscreen monitor selection, DPI and framebuffer queries,
  desktop window attributes, adaptive vsync and virtual canvas coordinates.

- **Custom shaders:** `nc_load_shader` (files) / `nc_load_shader_from_string`,
  `nc_unload_shader`, `nc_get_shader_location`, uniform setters
  (`nc_set_shader_value`, `_int`, `_matrix`), `nc_begin_shader_mode` /
  `nc_end_shader_mode`. Custom shaders replace the built-in 2D program and
  follow the documented aPos/aColor/aUV + uMvp/uTexture contract.
- **Shader hot reload** in debug builds (NDEBUG undefined): shaders loaded
  from files recompile automatically when the sources change; a broken
  edit keeps the last working program running. `nc_reload_shader` is the
  explicit form.
- **Render textures:** `nc_load_render_texture`, `nc_begin_texture_mode` /
  `nc_end_texture_mode`, `nc_unload_render_texture` — offscreen color +
  sampleable depth targets. Everything 2D and 3D works inside a target;
  target textures keep Nocturne's v=0-at-top convention, so they draw
  like any other texture (no manual flipping).
- **Render statistics:** `nc_get_render_stats` — draw calls, triangles,
  vertices and batch state changes per frame.
- New test suite `tests/test_shader.c` (40 pixel-verified checks), new
  examples `15_shaders.c` and `16_render_texture.c`.

### Added (Phase 3 — platforms)

- Windows x64 CMake build for MSVC and MinGW, with a relocatable
  `Nocturne::nocturne` target and native CTest support. The MSVC CI job
  builds the library, examples and tests and runs the audio suite.

- **Native Wayland support (alongside X11, runtime-selected):** the
  Linux library now compiles GLFW's X11 and Wayland backends into one
  binary; GLFW picks from the session at init (`XDG_SESSION_TYPE`,
  `WAYLAND_DISPLAY` vs `DISPLAY`) and the engine logs the active
  backend at window open. GL contexts come from GLX on X11 and EGL on
  Wayland (dlopened by GLFW, no extra link dependencies); libdecor is
  loaded at runtime when present, with GLFW's own decorations as the
  fallback. The Wayland protocol bindings GLFW needs are pre-generated
  into the vendored tree, so nothing new is needed at build time
  beyond `libwayland-dev`. CI runs the full test suite against a real
  headless compositor (weston), with `DISPLAY` unset so the Wayland
  path itself is exercised.
- **macOS support (Cocoa/NSGL):** `make` auto-detects macOS and builds
  the library, examples and test suite natively — Cocoa windows, NSGL
  contexts, CoreAudio through miniaudio, with GLFW's Objective-C sources
  compiled into the archive. CI runs the full test suite on an Apple
  Silicon runner plus a universal (arm64 + x86_64) build check, and
  releases gain a universal macOS artifact and the web playground as a
  zip. The legacy-compatible GL context the engine requests is exactly
  the 2.1-class context macOS provides without deprecation issues; a
  Metal backend remains future work (roadmap Phase 4+).
- The vendored GLFW allows non-accelerated NSGL pixel formats when
  `NOCTURNE_GL_ALLOW_SOFTWARE` is set (virtualized macOS - CI VMs,
  remote Macs - has no accelerated OpenGL renderer and upstream GLFW
  fails every window creation there; see `third_party/README.md`).
- **The GL renderer is now logged** at window open
  (`OpenGL <version> (<renderer>)`). Every CI log therefore states its
  renderer — on the headless runners it is Mesa's llvmpipe software
  rasterizer, which also documents the no-GPU path for VMs and
  containers (see `docs/API.md`, "Running without a GPU").
- **Web builds (Emscripten + WebGL2):** `make web` builds the library,
  every example and an in-browser playground page into `build-web/`
  (serve it with any static file server). GLFW 3.4 has no Emscripten
  backend, so the web build compiles a drop-in shim (`src/nc_webg.c` +
  `src/nc_webg.js`) over the canvas, DOM events and
  `navigator.getGamepads()` instead — desktop platforms keep the
  vendored GLFW, and game code compiles for both unchanged. The blocking
  game loop works under `-sASYNCIFY`, desktop-GLSL shaders are
  translated to GLSL ES 300 on the fly, audio runs on miniaudio's
  WebAudio backend, and `NC_PLATFORM_WEB` is defined for browser builds.
  All 16 examples were verified in a real (headless) browser: rendering,
  input edges, 60 FPS pacing, WebAudio init. CI builds the pages on
  every push.
- **Windows cross-compile from Linux (MinGW-w64):** `make windows` builds
  `libnocturne.a`, all 14 examples and all 5 test programs as static
  Win32/WGL executables in `build-windows/` (strict warnings, no MinGW
  runtime DLLs needed). CI cross-builds on every push, and releases attach
  a `nocturne-<tag>-windows-x64` tarball with the static library and
  example executables. Running the tests on a real Windows machine is the
  remaining step (tracked in the roadmap).

### Fixed

- **Nothing rendered on drivers whose GLSL linker assigns attribute
  locations in a different order** (Apple's does; Mesa's happens not
  to): the engine fed vertices to fixed attribute slots but never told
  the linker to use them, so shaders linked fine and then drew nothing
  - every batched 2D/3D draw vanished while clears worked. Attribute
  locations are now bound explicitly before linking (aPos/aNormal/aUV/
  aColor at slots 0..3, matching the vertex struct order), and the 2D
  and 3D pipelines share that one contract. Found via the new macOS CI
  job.
- **Font loading no longer crashes without a window:** the font
  entry points baked their atlas and touched the GL function table -
  all NULLs when `nc_open_window` had failed - instead of bailing out
  the way `nc_load_texture` already did. Found by the headless Wayland
  run (window creation failure plus a continuing test).
- **Music position on the silent null backend now tracks a wall
  clock.** miniaudio's null device is driven by a generic worker
  thread, and on GitHub's macOS runners that thread never delivers
  frames - engine time advanced but every music cursor sat at 0 (the
  last failing macOS CI check). The engine now anchors play/pause/
  seek on a monotonic clock whenever it is on the null backend, so
  positions are exact and platform-independent; real devices keep
  miniaudio's own cursor.
- **Audio devices that open but never run are now detected** and
  replaced by the silent null backend automatically. Virtualized
  macOS (the CI runners, some VDI hosts) exposes a CoreAudio HAL
  whose devices consume no frames: initialization "succeeded", but
  every sound and music cursor stayed at 0 forever. The engine now
  probes the audio clock once after init (~100 ms) and falls back -
  the only failing macOS CI check was exactly this.
- **Input edges were erased before game code could read them** (all
  platforms): the previous-frame keyboard/mouse/gamepad state was
  committed at the end of `nc_end_drawing()`, so `nc_key_pressed()` and
  friends were always false for input read after `nc_end_drawing()`.
  The commit now happens at the start of each frame's poll, keeping
  edges visible for the whole frame. Found by the web port's browser
  tests (`examples/02_input_basics.c` had never printed a single key,
  on desktop either).
- The mouse wheel callback was never registered with GLFW, so
  `nc_get_mouse_wheel()` always returned 0 outside the test suite.
- CI's Windows smoke check compared stale counts in a `[ a ] && [ b ]`
  form that cannot fail a step under `set -e`; it now uses standalone
  `test` lines with current counts.

### Changed

- The frame limiter's sleep is now portable: `Sleep()` on Windows,
  `nanosleep` elsewhere (`nanosleep` does not exist in MinGW). Test
  helpers in `test_audio.c` use the same split.

## [0.1.0] - 2026-12-18

First versioned snapshot: the Foundation phase (~6,900 lines of C99,
14 examples, 127 tests) plus everything Phase 2 (make it usable by others)
added on top.

### Added

- **Foundation (window/input):** window and OpenGL context, main loop, timing, FPS control,
  keyboard and mouse input (state + pressed/released edges), logging,
  vector/matrix/color math.
- **Foundation (2D):** 2D drawing — batched shapes, textures, sprites, TTF font
  baking plus a built-in font, `NcCamera2D`, scissor clipping, blend modes.
- **Foundation (audio):** sound effects (WAV/MP3/FLAC/OGG via miniaudio and
  stb_vorbis), music streaming, volume/pitch/pan, sounds from raw PCM.
- **Foundation (gamepads):** up to 16 pads, buttons, axes with deadzone,
  hotplug callback.
- **Foundation (3D):** `NcCamera3D`, primitives, generated meshes, OBJ models,
  Blinn-Phong lighting with 8 light slots.
- **Foundation (examples/docs):** 14 examples covering every feature,
  `docs/API.md`, Makefile and CMake builds, 127 tests (rendering verified
  by pixel readback, audio by state machines).
- **Phase 2 — licensing, CI, install:**
  - zlib `LICENSE` (same as GLFW and raylib: no friction for anyone).
  - Continuous integration on every push and pull request (GitHub Actions):
    `make check` under Xvfb with gcc and clang, strict warnings
    (`-Wall -Wextra -Wpedantic -Werror`), AddressSanitizer + UBSan with
    leak checking (system-graphics noise suppressed, not disabled), and a
    CMake build with `ctest` plus a `find_package(Nocturne)` round-trip.
  - `make install` now also installs a `nocturne.pc` pkg-config file; the
    CMake build installs `NocturneConfig.cmake` /
    `NocturneConfigVersion.cmake` so downstream projects can
    `find_package(Nocturne 0.1 REQUIRED)` and link `Nocturne::nocturne`.
  - Single-file amalgamation `nocturne_all.c` (`make amalgamation`,
    `make check-amalg` runs the full test suite against it).
  - Release workflow: pushing a `v*` tag builds and publishes prebuilt
    static libraries (release fails if the tag does not match
    `NC_VERSION_STRING`). Per project decision the first tag ships only
    when the whole roadmap is complete, so none exists yet.
  - `CONTRIBUTING.md`, issue and pull-request templates,
    `docs/CODE_STYLE.md`, `docs/roadmap.md`.

### Fixed

- The 3D renderer's internal state variable no longer collides with a
  local in `stb_image_write.h` when the library is compiled as one
  translation unit (`nc_draw3d.c` internal rename; no public API change).
