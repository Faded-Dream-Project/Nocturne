# Changelog

All notable changes to Nocturne are documented here. The format follows
[Keep a Changelog](https://keepachangelog.com/en/1.1.0/); versioning is
[Semantic Versioning](https://semver.org/) as exposed by the
`NC_VERSION_*` macros in `nocturne.h`.

Before 1.0 the API may change freely; breaking changes are listed here
explicitly so FDGP games can migrate in small steps.

## [Unreleased]

### Added (Phase 4 — renderer core and shaders)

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

- **Windows cross-compile from Linux (MinGW-w64):** `make windows` builds
  `libnocturne.a`, all 14 examples and all 5 test programs as static
  Win32/WGL executables in `build-windows/` (strict warnings, no MinGW
  runtime DLLs needed). CI cross-builds on every push, and releases attach
  a `nocturne-<tag>-windows-x64` tarball with the static library and
  example executables. Running the tests on a real Windows machine is the
  remaining step (tracked in the roadmap).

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
