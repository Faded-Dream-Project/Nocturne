# Nocturne - CMake build (alternative to the Makefile, portable to other OSes)
#
#   cmake -S . -B build/cmake
#   cmake --build build/cmake -j
#
# Options (default):
#   NOCTURNE_BUILD_EXAMPLES (ON)   build examples/
#   NOCTURNE_BUILD_TESTS    (ON)   build tests/ (use `ctest` or the check target)

cmake_minimum_required(VERSION 3.13)
project(nocturne C)

if(MSVC)
    # MSVC exposes C99 features such as compound literals in C11 mode.
    cmake_minimum_required(VERSION 3.21)
    set(CMAKE_C_STANDARD 11)
    add_compile_options(/utf-8 /bigobj)
    add_compile_definitions(_CRT_SECURE_NO_WARNINGS)
else()
    set(CMAKE_C_STANDARD 99)
endif()
set(CMAKE_C_STANDARD_REQUIRED ON)

# MinGW builds link the C runtime and winpthreads statically: a dynamically
# linked libwinpthread-1.dll kills every example on machines without the
# MinGW runtime installed (0xC0000135). Applies to the library target and,
# through INTERFACE, to everything that links it. MSVC ignores these.
if(WIN32 AND NOT MSVC)
    add_link_options(-static -static-libgcc)
endif()

option(NOCTURNE_BUILD_EXAMPLES "Build the example programs" ON)
option(NOCTURNE_BUILD_TESTS "Build the test programs" ON)

# The library version comes from nocturne.h (single source of truth).
file(STRINGS "${CMAKE_SOURCE_DIR}/nocturne.h" _nc_version_line
     REGEX "^#define NC_VERSION_STRING")
string(REGEX REPLACE ".*\"([0-9]+\\.[0-9]+\\.[0-9]+)\".*" "\\1"
       NOCTURNE_VERSION "${_nc_version_line}")
message(STATUS "Nocturne version: ${NOCTURNE_VERSION}")

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type (default Release)" FORCE)
endif()

file(GLOB NC_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/*.c")
set(NOCTURNE_RENDERER_SOURCE "" CACHE FILEPATH "Optional C source defining nc__custom_driver")
set(NOCTURNE_BACKEND "opengl" CACHE STRING "Rendering backend")
set_property(CACHE NOCTURNE_BACKEND PROPERTY STRINGS opengl vulkan d3d11 metal)
option(NOCTURNE_KMS "Use a Linux DRM/GBM display instead of a desktop window" OFF)
if(NOT NOCTURNE_BACKEND STREQUAL "opengl")
    if(NOCTURNE_RENDERER_SOURCE OR NOCTURNE_KMS OR ANDROID OR NOCTURNE_ANGLE_ROOT)
        message(FATAL_ERROR "Conflicting renderer or display options")
    endif()
    include(platform/gpu/backends.cmake)
endif()
if(NOCTURNE_RENDERER_SOURCE)
    foreach(module gl gl_device draw2d draw3d shader texture)
        list(REMOVE_ITEM NC_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/src/nc_${module}.c")
    endforeach()
    list(APPEND NC_SOURCES "${NOCTURNE_RENDERER_SOURCE}")
    set_source_files_properties(src/nc_gfx.c PROPERTIES COMPILE_DEFINITIONS "NC_GFX_DRIVER=nc__custom_driver")
    set_source_files_properties("${NOCTURNE_RENDERER_SOURCE}" PROPERTIES
        INCLUDE_DIRECTORIES "${CMAKE_CURRENT_SOURCE_DIR}/src")
endif()

option(NOCTURNE_PHYSICS "Build the optional 2D rigid body library" OFF)
if(NOCTURNE_PHYSICS)
    add_library(nocturne_physics STATIC physics/nc_physics.c)
    add_library(Nocturne::nocturne_physics ALIAS nocturne_physics)
    target_link_libraries(nocturne_physics PUBLIC nocturne)
    set_target_properties(nocturne_physics PROPERTIES POSITION_INDEPENDENT_CODE ON)
endif()

if(ANDROID OR IOS OR NOCTURNE_KMS)
    include(platform/native.cmake)
    return()
endif()

if(NOT WIN32 AND NOT UNIX)
    message(FATAL_ERROR "Select a supported desktop platform or native host.")
endif()

# --- Vendored GLFW, compiled directly (sources are self-guarded per platform) ---
file(GLOB NC_GLFW_SOURCES ${CMAKE_SOURCE_DIR}/third_party/glfw/src/*.c)
if(APPLE)
    enable_language(OBJC)
    file(GLOB NC_COCOA_SOURCES third_party/glfw/src/*.m)
    list(APPEND NC_GLFW_SOURCES ${NC_COCOA_SOURCES})
endif()
add_library(nc_glfw_vendored OBJECT ${NC_GLFW_SOURCES})
target_include_directories(nc_glfw_vendored PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/glfw/include
    ${CMAKE_SOURCE_DIR}/third_party/glfw/src)
if(WIN32)
    target_compile_definitions(nc_glfw_vendored PRIVATE _GLFW_WIN32)
elseif(APPLE)
    target_compile_definitions(nc_glfw_vendored PRIVATE _GLFW_COCOA)
else()
    target_compile_definitions(nc_glfw_vendored PRIVATE _GLFW_X11)
endif()
# Third-party code: warnings suppressed on purpose.
target_compile_options(nc_glfw_vendored PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>)

# --- Vendored miniaudio (implementation TU; wires in stb_vorbis for OGG) ---
add_library(nc_miniaudio_vendored OBJECT
    ${CMAKE_SOURCE_DIR}/third_party/miniaudio/miniaudio.c)
target_include_directories(nc_miniaudio_vendored PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/stb
    ${CMAKE_SOURCE_DIR}/third_party/miniaudio)
target_compile_options(nc_miniaudio_vendored PRIVATE $<IF:$<C_COMPILER_ID:MSVC>,/w,-w>)

# --- Nocturne itself ---
add_library(nocturne STATIC ${NC_SOURCES}
    $<TARGET_OBJECTS:nc_glfw_vendored>
    $<TARGET_OBJECTS:nc_miniaudio_vendored>)
if(NC_DEVICE)
    nc_enable_device()
endif()
target_include_directories(nocturne
    PUBLIC $<BUILD_INTERFACE:${CMAKE_SOURCE_DIR}>
    PRIVATE ${CMAKE_SOURCE_DIR}/third_party/glfw/include # nc_internal.h -> GLFW/glfw3.h
    PRIVATE ${CMAKE_SOURCE_DIR}/third_party/stb
    PRIVATE ${CMAKE_SOURCE_DIR}/third_party/miniaudio)
set(NOCTURNE_GRAPHICS "default" CACHE STRING "Graphics profile")
set_property(CACHE NOCTURNE_GRAPHICS PROPERTY STRINGS default gles3 gl33)
if(NC_DEVICE AND NOT NOCTURNE_GRAPHICS STREQUAL "default")
    message(FATAL_ERROR "NOCTURNE_GRAPHICS selects an OpenGL profile only")
elseif(NOCTURNE_GRAPHICS STREQUAL "gles3")
    target_compile_definitions(nocturne PRIVATE NC_GLES3)
elseif(NOCTURNE_GRAPHICS STREQUAL "gl33")
    target_compile_definitions(nocturne PRIVATE NC_GL33)
elseif(NOT NOCTURNE_GRAPHICS STREQUAL "default")
    message(FATAL_ERROR "Unknown graphics profile: ${NOCTURNE_GRAPHICS}")
endif()

if(MSVC)
    target_compile_options(nocturne PRIVATE /W3)
else()
    target_compile_options(nocturne PRIVATE -Wall -Wextra -Wshadow)
endif()

if(WIN32)
    target_link_libraries(nocturne PUBLIC
        opengl32 gdi32 user32 shell32 imm32 ole32 oleaut32 uuid winmm)
elseif(APPLE)
    target_link_libraries(nocturne PUBLIC "-framework Cocoa" "-framework IOKit"
        "-framework CoreVideo" "-framework CoreAudio" "-framework AudioToolbox"
        "-framework AudioUnit" "-framework CoreFoundation")
else()
    set(THREADS_PREFER_PTHREAD_FLAG ON)
    find_package(Threads REQUIRED)
    target_link_libraries(nocturne PUBLIC
        X11 Xrandr Xcursor Xinerama Xi xkbcommon
        Threads::Threads ${CMAKE_DL_LIBS} m)
endif()

option(NOCTURNE_SDL3 "Enable SDL3 gamepad features and secondary tool windows" OFF)
if(NOCTURNE_SDL3)
    find_package(SDL3 3.2 CONFIG REQUIRED)
    target_compile_definitions(nocturne PRIVATE NC_SDL3)
    target_link_libraries(nocturne PUBLIC SDL3::SDL3)
endif()

option(NOCTURNE_PANGO "Enable shaped text and system emoji fonts via PangoCairo" OFF)
if(NOCTURNE_PANGO)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(PANGO REQUIRED IMPORTED_TARGET pangocairo>=1.38)
    target_compile_definitions(nocturne PRIVATE NC_PANGO)
    target_link_libraries(nocturne PUBLIC PkgConfig::PANGO)
endif()

# --- Examples ---
if(NOCTURNE_BUILD_EXAMPLES)
    file(GLOB NC_EXAMPLES ${CMAKE_SOURCE_DIR}/examples/*.c)
    set(NC_EXAMPLE_DIR "${CMAKE_BINARY_DIR}/examples")
    if(CMAKE_CONFIGURATION_TYPES)
        string(APPEND NC_EXAMPLE_DIR "/$<CONFIG>")
    endif()
    add_custom_target(nc_example_assets
        COMMAND ${CMAKE_COMMAND} -E copy_directory
                "${CMAKE_SOURCE_DIR}/examples/assets" "${NC_EXAMPLE_DIR}/assets"
        VERBATIM)
    foreach(example ${NC_EXAMPLES})
        get_filename_component(name ${example} NAME_WE)
        add_executable(${name} ${example})
        if(name MATCHES "^(21|33|36|37)_")
            add_dependencies(${name} nc_example_assets)
        endif()
        target_link_libraries(${name} PRIVATE nocturne)
        set_target_properties(${name} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/examples)
    endforeach()
endif()

# --- Tests ---
if(NOCTURNE_BUILD_TESTS)
    enable_testing()
    file(GLOB NC_TESTS ${CMAKE_SOURCE_DIR}/tests/test_*.c)
    foreach(test ${NC_TESTS})
        get_filename_component(name ${test} NAME_WE)
        add_executable(${name} ${test})
        if(NOCTURNE_SDL3 AND name STREQUAL "test_input")
            target_compile_definitions(${name} PRIVATE NC_SDL3)
        endif()
        target_link_libraries(${name} PRIVATE nocturne)
        # tests/run_tests.sh expects the binaries under <build>/tests/,
        # the same layout the Makefile produces.
        set_target_properties(${name} PROPERTIES
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/tests)
        if(WIN32)
            add_test(NAME ${name} COMMAND ${name} WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
        else()
            add_test(NAME ${name}
                     COMMAND ${CMAKE_SOURCE_DIR}/tests/run_tests.sh ${CMAKE_BINARY_DIR} ${name})
        endif()
        list(APPEND NC_TEST_TARGETS ${name})
    endforeach()
    if(NOCTURNE_PHYSICS)
        add_executable(test_physics physics/test_physics.c)
        target_link_libraries(test_physics PRIVATE nocturne_physics)
        add_test(NAME test_physics COMMAND test_physics)
        list(APPEND NC_TEST_TARGETS test_physics)
    endif()
    add_custom_target(check
        COMMAND ${CMAKE_CTEST_COMMAND} -C "$<CONFIG>" --output-on-failure
        DEPENDS ${NC_TEST_TARGETS}
        WORKING_DIRECTORY ${CMAKE_BINARY_DIR})
endif()

# --- Install: libnocturne.a, nocturne.h, pkg-config and find_package support ---
include(GNUInstallDirs)
include(CMakePackageConfigHelpers)

install(TARGETS nocturne EXPORT NocturneTargets
        ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
        INCLUDES DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
if(NOCTURNE_PHYSICS)
    install(TARGETS nocturne_physics EXPORT NocturneTargets
            ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR})
endif()
install(EXPORT NocturneTargets NAMESPACE Nocturne::
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Nocturne)
install(FILES nocturne.h
        DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})

# Export the static link dependencies of the selected renderer.
if(NOT WIN32)
    set(prefix "${CMAKE_INSTALL_PREFIX}")
    set(version "${NOCTURNE_VERSION}")
    if(APPLE)
        set(system_libs "-framework Cocoa -framework IOKit -framework CoreVideo -framework CoreAudio -framework AudioToolbox -framework AudioUnit -framework CoreFoundation")
        if(NOCTURNE_BACKEND STREQUAL "metal")
            string(APPEND system_libs " -framework Metal -framework QuartzCore")
        endif()
    else()
        set(system_libs "-lX11 -lXrandr -lXcursor -lXinerama -lXi -lxkbcommon -lpthread -ldl -lm")
        if(NOCTURNE_BACKEND STREQUAL "vulkan")
            string(APPEND system_libs " -lvulkan")
        endif()
    endif()
    if(NOCTURNE_SDL3)
        string(APPEND system_libs " -lSDL3")
    endif()
    if(NOCTURNE_PANGO)
        string(JOIN " " pango_link_flags ${PANGO_LDFLAGS})
        string(APPEND system_libs " ${pango_link_flags}")
    endif()
    configure_file(nocturne.pc.in nocturne.pc @ONLY)
    install(FILES ${CMAKE_BINARY_DIR}/nocturne.pc
            DESTINATION ${CMAKE_INSTALL_LIBDIR}/pkgconfig)
endif()

# find_package(Nocturne) support.
configure_package_config_file(
    cmake/NocturneConfig.cmake.in
    ${CMAKE_BINARY_DIR}/NocturneConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Nocturne)
write_basic_package_version_file(
    ${CMAKE_BINARY_DIR}/NocturneConfigVersion.cmake
    VERSION ${NOCTURNE_VERSION}
    COMPATIBILITY SameMajorVersion)
install(FILES ${CMAKE_BINARY_DIR}/NocturneConfig.cmake
              ${CMAKE_BINARY_DIR}/NocturneConfigVersion.cmake
        DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/Nocturne)
