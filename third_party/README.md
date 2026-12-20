# Third-party libraries

Nocturne vendors the following libraries under this directory. Each keeps its
upstream license file. Platform SDKs and optional native display libraries are described below.

| Library | Version / commit | Used for | License | Upstream |
|---|---|---|---|---|
| GLFW | 3.4 (commit `7b6aead9fb88b3623e3b3725ebb42670cbe4c579`) | Window creation, OpenGL context, keyboard/mouse/gamepad input, timing | zlib | https://github.com/glfw/glfw |
| stb | commit `6b5799bae8a1fe3792691ef4b72ae26434c3e799` | `stb_image.h` (image decoding), `stb_image_write.h` (PNG screenshots), `stb_truetype.h` (font baking), `stb_vorbis.c` (OGG decoding) | Public Domain / MIT | https://github.com/nothings/stb |
| miniaudio | 0.11.26 (commit `877ea4a7c2601c7b0f2a44e83dfac42e6470fea6`) | Audio output device, mixing, biquad low/high-pass filters, WAV/MP3/FLAC decoding | MIT-0 | https://github.com/mackron/miniaudio |
| cgltf | v1.15 | glTF and GLB parsing, buffer access, node transforms | MIT (in header) | https://github.com/jkuhlmann/cgltf |
| Model 3D SDK | 1.0.0 | Binary and ASCII mesh decoding, including compressed chunks | MIT (in header) | https://gitlab.com/bztsrc/model3d |
| cJSON | 1.7.18 | Shared parser for Tiled JSON and MSDF atlas metrics | MIT (in source) | https://github.com/DaveGamble/cJSON |
| yxml | vendored C parser | Streaming TMX and TSX parsing with entity and nesting handling | MIT (in source) | https://dev.yorhel.nl/yxml |
| Shaderc | 2025.2 (C headers) | Optional Vulkan SDK compiler for GLSL source and hot reload. Precompiled SPIR-V works without the shared library. | Apache-2.0 | https://github.com/google/shaderc |
| sokol_gfx | commit `01538378638083c7e724b48126b5ae8f061c5616` | Native GPU resources, commands and pipelines | zlib (in header) | https://github.com/floooh/sokol |

The native renderer uses the unmodified `sokol/sokol_gfx.h` header.
Review the Vulkan readback bridge in `platform/gpu/sokol.c` when upgrading.
Regenerate the checked-in shader headers with
`python3 scripts/generate_gpu_shaders.py` and `sokol-shdc` on PATH
([tool revision](https://github.com/floooh/sokol-tools-bin/tree/4f5b2796806875dcf0a5a5dfa9f9dab462726a5e)).
Normal builds use the generated headers directly.

## Native display dependencies

The Android host compiles the NDK's native app glue directly from the
selected NDK. UIKit, QuartzCore and EAGL come from the Apple SDK. Linux
direct display builds link system libdrm, GBM and EGL to allocate scanout
buffers and present frames without a window server. These platform
components are supplied by the selected SDK or operating system.

An optional iOS build can use a developer-supplied [ANGLE](https://chromium.googlesource.com/angle/angle/)
distribution. This lets the GLES driver present through Metal using
[ANGLE's Metal window surface](https://chromium.googlesource.com/angle/angle/+/6d0f0d10ffda91a5839692eb935a5a3a57648af0/src/libANGLE/renderer/metal/SurfaceMtl.mm)
and [EGL platform selection](https://chromium.googlesource.com/angle/angle/+/master/include/EGL/eglext_angle.h).
No ANGLE binaries are bundled or fetched by the default builds.

## Notes

- **cgltf** provides a C99 parser for JSON scenes, binary containers,
  external buffers, sparse accessors and animation data in one header.
  This keeps the file format logic separate from Nocturne's GPU resources
  and avoids a second JSON dependency.

- **GLFW** is compiled directly by Nocturne's build (Makefile and CMake) from
  `glfw/src/*.c` using the hand-written `glfw/src/glfw_config.h`, which selects
  the X11/GLX/POSIX platform. This is GLFW's documented way to build without
  its own CMake project. The template `glfw_config.h.in` was removed; the
  config file carries comments explaining each selection.
- **miniaudio** is compiled via `miniaudio.c` (implementation define).
- **stb** headers are included from single implementation points inside
  Nocturne sources.
- The default font bitmap baked into the library was rendered from
  DejaVu Sans (copyright Bitstream Vera / DejaVu project, license file at
  `third_party/licenses/DejaVuSans-LICENSE.txt`).

## Local patches to vendored code

- **glfw/src/wl_init.c**: `wl_seat_get_version` is only called when a
  seat was actually advertised. Compositors without input support
  (weston's headless backend, used by the Wayland CI job) expose no
  wl_seat and upstream dereferences NULL. Re-apply when updating GLFW.
- **glfw/src/nsgl_context.m**: `NSOpenGLPFAAccelerated` is only added to
  the CGL pixel format request when `NOCTURNE_GL_ALLOW_SOFTWARE` is *not*
  set. Virtualized macOS (the GitHub CI runners) has no accelerated
  OpenGL renderer, and upstream GLFW then fails every window creation;
  the env var opts into whatever renderer CGL offers. Re-apply when
  updating GLFW.

## Generated Wayland protocol files

`glfw/src/*-client-protocol.h` and `*-client-protocol-code.h` are the
Wayland protocol bindings GLFW's `wl_*.c` sources include. They were
generated with `wayland-scanner` from:

- `wayland.xml` (core) from Debian trixie's `libwayland-bin` 1.23.1
- the `wayland-protocols` 1.44 XMLs: xdg-shell, viewporter,
  fractional-scale-v1, xdg-activation-v1, xdg-decoration-unstable-v1,
  relative-pointer-unstable-v1, pointer-constraints-unstable-v1,
  idle-inhibit-unstable-v1

They are committed so builds never need wayland-scanner or the XMLs
(the Wayland backend must build wherever the X11 one does). Regenerate
with `scripts/gen_wayland_protocols.sh` (edit the version notes there
if the protocol set changes upstream).

## Updating

Replace the directory contents with a newer upstream copy, keep the license
files, update the table above with the new version/commit, and re-apply
the local patches listed above. Nocturne code
must build cleanly against the new version before it is committed.

The optional PangoCairo system integration reuses installed font discovery,
HarfBuzz shaping, bidirectional layout and emoji rendering. It avoids
bundling a platform font stack and is disabled by default.
