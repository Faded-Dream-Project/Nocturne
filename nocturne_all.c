/*
    nocturne_all.c - single-translation-unit build of Nocturne

    Nocturne is normally compiled as one object per module. This file
    includes every module into one translation unit instead, which gives
    the compiler full visibility across modules (cross-module inlining,
    better dead-code elimination, one precompiled header's worth of work
    instead of fifteen) and lets a game build Nocturne by adding a single
    .c file to its build:

        cc my_game.c nocturne_all.c -lX11 -lXrandr -lXcursor \
           -lXinerama -lXi -lxkbcommon -lpthread -ldl -lm

    The vendored GLFW and miniaudio sources are NOT included here: they
    stay separate objects (or use `make amalgamation`, which links them
    into build/<platform>/libnocturne_all.a for you). The includes must come after
    nc_internal.h is first pulled in, which each module does itself.

    Order is alphabetical by file name; no module depends on another
    module's internals being included first (they each include
    "nc_internal.h" at the top).
*/

#include "src/nc_animation.c"
#include "src/nc_audio.c"
#include "src/nc_camera2d.c"
#include "src/nc_collision.c"
#include "src/nc_navigation.c"
#include "src/nc_spatial.c"
#include "src/nc_core.c"
#include "src/nc_default_font.c"
#include "src/nc_draw2d.c"
#include "src/nc_draw3d.c"
#include "src/nc_font.c"
#include "src/nc_gamepad.c"
#include "src/nc_geometry.c"
#include "src/nc_gfx.c"
#include "src/nc_gl.c"
#include "src/nc_gl_device.c"
#include "src/nc_gltf.c"
#include "src/nc_jobs.c"
#include "src/nc_image.c"
#include "src/nc_input.c"
#include "src/nc_math.c"
// Win32 headers in preceding modules define legacy memory-model macros
// that collide with the LOD distance parameters in nc_mesh.c.
#ifdef _WIN32
#undef near
#undef far
#endif
#include "src/nc_mesh.c"
#include "src/nc_m3d.c"
#include "src/nc_effects.c"
#include "src/nc_text.c"
#include "src/nc_tilemap.c"
#include "src/nc_shapes2d.c"
#include "src/nc_particle_preset.c"
#include "src/nc_particles.c"
#include "src/nc_post.c"
#include "src/nc_resource.c"
#include "src/nc_scene.c"
#include "src/nc_shader.c"
#include "src/nc_texture.c"
#include "src/nc_tools.c"
#include "src/nc_tween.c"
#include "src/nc_webg.c" // web only: no-op on desktop platforms
#include "src/nc_voxel.c"
#include "src/nc_window.c"
