# Nocturne - CMake build (alternative to the Makefile, portable to other OSes)
#
#   cmake -B build
#   cmake --build build -j
#
# Options (default):
#   NOCTURNE_BUILD_EXAMPLES (ON)   build examples/
#   NOCTURNE_BUILD_TESTS    (ON)   build tests/ (use `ctest` or the check target)

cmake_minimum_required(VERSION 3.13)
project(nocturne C)

set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

option(NOCTURNE_BUILD_EXAMPLES "Build the example programs" ON)
option(NOCTURNE_BUILD_TESTS "Build the test programs" ON)

if(NOT (UNIX AND NOT APPLE))
    message(FATAL_ERROR "This build currently supports Linux/X11. See the Makefile for the platform selection.")
endif()

# --- Vendored GLFW, compiled directly (sources are self-guarded per platform) ---
file(GLOB NC_GLFW_SOURCES ${CMAKE_SOURCE_DIR}/third_party/glfw/src/*.c)
add_library(nc_glfw_vendored OBJECT ${NC_GLFW_SOURCES})
target_include_directories(nc_glfw_vendored PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/glfw/include
    ${CMAKE_SOURCE_DIR}/third_party/glfw/src)
target_compile_definitions(nc_glfw_vendored PRIVATE _GLFW_X11)
# Third-party code: warnings suppressed on purpose.
target_compile_options(nc_glfw_vendored PRIVATE -w)

# --- Vendored miniaudio (implementation TU; wires in stb_vorbis for OGG) ---
add_library(nc_miniaudio_vendored OBJECT
    ${CMAKE_SOURCE_DIR}/third_party/miniaudio/miniaudio.c)
target_include_directories(nc_miniaudio_vendored PRIVATE
    ${CMAKE_SOURCE_DIR}/third_party/stb
    ${CMAKE_SOURCE_DIR}/third_party/miniaudio)
target_compile_options(nc_miniaudio_vendored PRIVATE -w)

# --- Nocturne itself ---
file(GLOB NC_SOURCES ${CMAKE_SOURCE_DIR}/src/*.c)
add_library(nocturne STATIC ${NC_SOURCES}
    $<TARGET_OBJECTS:nc_glfw_vendored>
    $<TARGET_OBJECTS:nc_miniaudio_vendored>)
target_include_directories(nocturne
    PUBLIC ${CMAKE_SOURCE_DIR}                          # nocturne.h at repo root
    PRIVATE ${CMAKE_SOURCE_DIR}/third_party/glfw/include # nc_internal.h -> GLFW/glfw3.h
    PRIVATE ${CMAKE_SOURCE_DIR}/third_party/stb
    PRIVATE ${CMAKE_SOURCE_DIR}/third_party/miniaudio)
target_compile_options(nocturne PRIVATE -Wall -Wextra -Wshadow)

set(THREADS_PREFER_PTHREAD_FLAG ON)
find_package(Threads REQUIRED)
target_link_libraries(nocturne PUBLIC
    X11 Xrandr Xcursor Xinerama Xi xkbcommon
    Threads::Threads ${CMAKE_DL_LIBS} m)

# --- Examples ---
if(NOCTURNE_BUILD_EXAMPLES)
    file(GLOB NC_EXAMPLES ${CMAKE_SOURCE_DIR}/examples/*.c)
    foreach(example ${NC_EXAMPLES})
        get_filename_component(name ${example} NAME_WE)
        add_executable(${name} ${example})
        target_link_libraries(${name} PRIVATE nocturne)
    endforeach()
endif()

# --- Tests ---
if(NOCTURNE_BUILD_TESTS)
    enable_testing()
    file(GLOB NC_TESTS ${CMAKE_SOURCE_DIR}/tests/test_*.c)
    foreach(test ${NC_TESTS})
        get_filename_component(name ${test} NAME_WE)
        add_executable(${name} ${test})
        target_link_libraries(${name} PRIVATE nocturne)
        add_test(NAME ${name} COMMAND tests/run_tests.sh ${CMAKE_BINARY_DIR} ${name})
    endforeach()
    add_custom_target(check
        COMMAND tests/run_tests.sh ${CMAKE_BINARY_DIR}
        WORKING_DIRECTORY ${CMAKE_SOURCE_DIR})
endif()
