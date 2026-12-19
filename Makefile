# Nocturne - build the library, examples and tests on Linux.
#
#   make            build libnocturne.a + all examples
#   make lib        build the library only
#   make examples   build the examples (implies lib)
#   make tests      build the test programs
#   make check      run the tests (uses $DISPLAY, falls back to xvfb)
#   make amalgamation   build build/libnocturne_all.a (single-TU Nocturne)
#   make check-amalg   run the test suite against the amalgamation build
#   make windows    cross-compile everything for Windows (MinGW-w64)
#   make web        build the library, all examples and a playground page
#                   as browser pages (Emscripten/WebGL2) into build-web/
#   make install    install to PREFIX (default /usr/local) + pkg-config file
#   make clean      remove build/
#
# Everything is built with one command: `make`. Override CC or CFLAGS if
# needed; NC flags always include -Wall -Wextra for Nocturne's own code.
# STRICT=1 adds -Wpedantic -Werror (what CI enforces). AMALG=1 swaps the
# per-module objects for the single-TU nocturne_all.c build. PLATFORM
# selects the target: linux (default on Linux), macos (default on macOS),
# windows or web; `make windows` and `make web` pass it for you.
#
# On Debian/Ubuntu the cross compiler comes from:
#   sudo apt install gcc-mingw-w64-x86-64

CC      ?= cc
AR      ?= ar
PREFIX  ?= /usr/local
BUILD   ?= build

# Platform selection. GLFW compiles the sources for every platform and
# keeps only the one named by the define, so the same file list builds
# the X11, Win32 or Cocoa backend. Linux and macOS are auto-detected;
# windows and web are cross builds passed in by `make windows`/`make web`.
# (No parens in the $(shell ...): the `)` in `Darwin)` would end make's
# own parse of the expression.)
PLATFORM ?= $(shell uname -s | grep -q Darwin && echo macos || echo linux)

# Each platform block below is self-contained (no `else ifeq` chains:
# Apple still ships GNU make 3.81), and a typo in PLATFORM is an error
# instead of silently building Linux.

ifeq ($(PLATFORM),windows)
CROSS   ?= x86_64-w64-mingw32
CC       = $(CROSS)-gcc
AR       = $(CROSS)-ar
BUILD    = build-windows
GLFW_PLATFORM_DEF = -D_GLFW_WIN32
# Windows system libraries: OpenGL (WGL), GDI/user32 (windows), shell32,
# IMM/OLE (GLFW clipboard), winmm (joystick/time), WASAPI (miniaudio).
LIBS = -lopengl32 -lgdi32 -luser32 -lshell32 -limm32 -lole32 -loleaut32 -luuid -lwinmm
# Fully static binaries: no MinGW runtime DLLs to ship next to the game.
LDFLAGS += -static
EXE = .exe
endif

ifeq ($(PLATFORM),web)
CC = emcc
AR = emar
BUILD := build-web
GLFW_PLATFORM_DEF = # no GLFW sources: src/nc_webg.c is the web backend
LIBS =
EXE =
# The browser owns the main thread: ASYNCIFY lets the frame limiter's
# sleep and miniaudio's WebAudio init yield to the event loop, which is
# what makes the plain blocking game loop work in a browser. The WebGL2
# context is created in nc_webg.c; the canvas events are in nc_webg.js.
LDFLAGS += -sASYNCIFY -sALLOW_MEMORY_GROWTH=1 -sFORCE_FILESYSTEM=1 \
           -sMIN_WEBGL_VERSION=2 -sMAX_WEBGL_VERSION=2 \
           --js-library src/nc_webg.js
endif

ifeq ($(PLATFORM),macos)
GLFW_PLATFORM_DEF = -D_GLFW_COCOA
# macOS system frameworks: Cocoa windows + events, IOKit joysticks and
# monitors, CoreVideo display modes, and the CoreAudio frameworks
# miniaudio's default backend links against. GL entry points come
# through the NSGL context (glfwGetProcAddress), so no OpenGL link line.
LIBS = -framework Cocoa -framework IOKit -framework CoreFoundation \
       -framework CoreVideo -framework CoreAudio -framework AudioUnit \
       -framework AudioToolbox
EXE =
endif

ifeq ($(PLATFORM),linux)
# Both Linux window systems in one binary: GLFW picks X11 or Wayland at
# init from the session environment (XDG_SESSION_TYPE / WAYLAND_DISPLAY
# vs DISPLAY), see platform.c in the vendored GLFW. The Wayland protocol
# headers GLFW includes are pre-generated in third_party/glfw/src/
# (regen script in scripts/, versions in third_party/README.md).
GLFW_PLATFORM_DEF = -D_GLFW_X11 -D_GLFW_WAYLAND
# Libraries the vendored windowing code links against on Linux: the X11
# set plus the Wayland client and cursor libraries. GL contexts come
# from GLX (X11) and EGL (Wayland); GLFW dlopens libEGL itself when it
# needs it, so it is not on the link line. libdecor is also dlopened
# optionally at runtime.
LIBS = -lX11 -lXrandr -lXcursor -lXinerama -lXi -lwayland-client -lwayland-cursor -lxkbcommon -lpthread -ldl -lm
EXE =
endif

ifneq ($(PLATFORM),$(filter $(PLATFORM),linux macos windows web))
$(error unknown PLATFORM '$(PLATFORM)': expected linux, macos, windows or web)
endif

# Nocturne's own code: strict C99, all warnings.
NC_FLAGS   = -std=c99 -Wall -Wextra -Wshadow -O2 -I. -Ithird_party/glfw/include -Ithird_party/stb -Ithird_party/miniaudio

# Separate outputs prevent reusing objects from a different GL profile.
GRAPHICS ?= default
ifeq ($(GRAPHICS),gles3)
NC_FLAGS += -DNC_GLES3
BUILD := $(BUILD)-gles3
endif
ifeq ($(GRAPHICS),gl33)
NC_FLAGS += -DNC_GL33
BUILD := $(BUILD)-gl33
endif
ifeq ($(filter $(GRAPHICS),default gles3 gl33),)
$(error expected GRAPHICS=default, gles3 or gl33)
endif

# Strict mode (used by CI): pedantic ISO C99 and warnings are errors.
# Applies to Nocturne's own code, examples and tests only, never to the
# vendored third-party sources.
ifeq ($(STRICT),1)
NC_FLAGS += -Wpedantic -Werror
endif

# Vendored GLFW: platform selection define; warnings muted (not our code).
GLFW_FLAGS = $(GLFW_PLATFORM_DEF) -w -O2 -Ithird_party/glfw/include -Ithird_party/glfw/src

NC_SRC   := $(wildcard src/*.c)
GLFW_SRC := $(wildcard third_party/glfw/src/*.c)

# The web backend replaces GLFW entirely (src/nc_webg.c + src/nc_webg.js).
# On every other platform nc_webg.c is a no-op that is kept out of the
# build, so it never lands in desktop archives.
ifeq ($(PLATFORM),web)
GLFW_SRC :=
else
NC_SRC := $(filter-out src/nc_webg.c,$(NC_SRC))
endif
NC_OBJ   := $(NC_SRC:src/%.c=$(BUILD)/nc/%.o)
GLFW_OBJ := $(GLFW_SRC:third_party/glfw/src/%.c=$(BUILD)/glfw/%.o)

# GLFW's Cocoa backend is written in Objective-C (cocoa_*.m,
# nsgl_context.m); only macOS compiles them, with the same muted flags.
ifeq ($(PLATFORM),macos)
GLFW_M_SRC := $(wildcard third_party/glfw/src/*.m)
else
GLFW_M_SRC :=
endif
GLFW_MOBJ := $(GLFW_M_SRC:third_party/glfw/src/%.m=$(BUILD)/glfw/%.o)

# Amalgamation: all of Nocturne compiled as one translation unit
# (nocturne_all.c). With AMALG=1 the library archive is built from that
# single object instead of the per-module objects, so `make check AMALG=1`
# runs the full test suite against the single-TU build.
AMALG_OBJ := $(BUILD)/nc/nocturne_all.o
ifeq ($(AMALG),1)
NC_OBJ    := $(AMALG_OBJ)
endif

# miniaudio implementation TU (includes stb_vorbis for OGG support).
MA_OBJ := $(BUILD)/miniaudio/miniaudio.o
MA_FLAGS = -w -O2 -Ithird_party/stb -Ithird_party/miniaudio

EXAMPLE_SRC := $(wildcard examples/*.c)
EXAMPLE_BIN := $(EXAMPLE_SRC:examples/%.c=$(BUILD)/examples/%$(EXE))

ifeq ($(PLATFORM),web)
# Web pages sit flat in build-web/, next to the playground index.
EXAMPLE_BIN := $(EXAMPLE_SRC:examples/%.c=$(BUILD)/%.html)
endif

TEST_SRC := $(wildcard tests/test_*.c)
TEST_BIN := $(TEST_SRC:tests/%.c=$(BUILD)/tests/%$(EXE))

# `make` builds the library and the examples, nothing else (the web
# rules below must never become the default goal).
.DEFAULT_GOAL := all

.PHONY: all lib examples tests check amalgamation check-amalg windows web install clean

all: lib examples

lib: $(BUILD)/libnocturne.a

examples: $(EXAMPLE_BIN)

tests: $(TEST_BIN)

check: tests
	bash tests/run_tests.sh $(BUILD)

# Cross-compile the library, every example and the test programs for
# Windows with MinGW-w64. This proves everything compiles and links for
# the Win32/WGL platform; the test binaries themselves can only run on
# a Windows machine.
windows:
	$(MAKE) PLATFORM=windows STRICT=$(STRICT) all tests

# Build the library, all examples and the playground index as browser
# pages (Emscripten/WebGL2); serve them with any static file server,
# e.g.  python3 -m http.server -d build-web
web:
	$(MAKE) PLATFORM=web STRICT=$(STRICT) $(WEB_DIR)/index.html

# The web build needs the output directory and flags from the web
# branch of the platform section at the top of this file.
WEB_DIR := build-web

# Link one example as a browser page: library + ASYNCIFY/WebGL2 flags
# (the LDFLAGS in the web branch above) + the Nocturne canvas shell.
ifeq ($(PLATFORM),web)
$(WEB_DIR)/%.html: examples/%.c $(BUILD)/libnocturne.a web/shell.html src/nc_webg.js
	@mkdir -p $(WEB_DIR)
	$(CC) $(NC_FLAGS) $< $(BUILD)/libnocturne.a $(LDFLAGS) $(LIBS) \
	      --shell-file web/shell.html -o $@
endif

# The playground lists every built example (manifest generated from the
# pages above) and runs the selected one in an iframe.
$(WEB_DIR)/index.html: $(EXAMPLE_BIN) web/playground.html web/make_manifest.py
	@mkdir -p $(WEB_DIR)
	cp web/playground.html $@
	python3 web/make_manifest.py $(WEB_DIR) > $(WEB_DIR)/manifest.json
	@echo "web playground + $(words $(EXAMPLE_BIN)) example pages in $(WEB_DIR)/" 

# Build the single-translation-unit archive (nocturne_all.c + vendored
# GLFW + miniaudio). A game links against it exactly like libnocturne.a.
amalgamation: $(BUILD)/libnocturne_all.a

# Run the whole test suite against the amalgamation build.
check-amalg: amalgamation
	$(MAKE) AMALG=1 STRICT=$(STRICT) BUILD=$(BUILD)-amalg check

# The single archive bundles Nocturne + the vendored GLFW objects, so games
# only ever link -lnocturne (plus the system libraries above).
$(BUILD)/libnocturne.a: $(NC_OBJ) $(GLFW_OBJ) $(GLFW_MOBJ) $(MA_OBJ)
	@mkdir -p $(BUILD)
	$(AR) rcs $@ $(NC_OBJ) $(GLFW_OBJ) $(GLFW_MOBJ) $(MA_OBJ)

# Same, but Nocturne's code comes from the one-TU object.
$(BUILD)/libnocturne_all.a: $(AMALG_OBJ) $(GLFW_OBJ) $(GLFW_MOBJ) $(MA_OBJ)
	@mkdir -p $(BUILD)
	$(AR) rcs $@ $(AMALG_OBJ) $(GLFW_OBJ) $(GLFW_MOBJ) $(MA_OBJ)

$(BUILD)/nc/%.o: src/%.c nocturne.h $(wildcard src/*.h)
	@mkdir -p $(BUILD)/nc
	$(CC) $(NC_FLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/nc/nocturne_all.o: nocturne_all.c nocturne.h $(NC_SRC) $(wildcard src/*.h)
	@mkdir -p $(BUILD)/nc
	$(CC) $(NC_FLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/glfw/%.o: third_party/glfw/src/%.c
	@mkdir -p $(BUILD)/glfw
	$(CC) $(GLFW_FLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/glfw/%.o: third_party/glfw/src/%.m
	@mkdir -p $(BUILD)/glfw
	$(CC) $(GLFW_FLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/miniaudio/miniaudio.o: third_party/miniaudio/miniaudio.c
	@mkdir -p $(BUILD)/miniaudio
	$(CC) $(MA_FLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/examples/%$(EXE): examples/%.c $(BUILD)/libnocturne.a
	@mkdir -p $(BUILD)/examples
	$(CC) $(NC_FLAGS) $(CFLAGS) $< $(BUILD)/libnocturne.a $(LDFLAGS) $(LIBS) -o $@

$(BUILD)/tests/%$(EXE): tests/%.c $(BUILD)/libnocturne.a
	@mkdir -p $(BUILD)/tests
	$(CC) $(NC_FLAGS) $(CFLAGS) $< $(BUILD)/libnocturne.a $(LDFLAGS) $(LIBS) -o $@

# Version read from nocturne.h, so the installed .pc can never drift.
# (No "#" and no parens in the $(shell ...) command: Apple still ships
# GNU make 3.81, which takes the # as a line comment - swallowing the
# closing paren of the function call - and trips over \( \) escapes.)
NC_VERSION := $(shell grep 'define NC_VERSION_STRING' nocturne.h | cut -d '"' -f 2)

install: lib
	install -d $(DESTDIR)$(PREFIX)/lib $(DESTDIR)$(PREFIX)/include \
	           $(DESTDIR)$(PREFIX)/lib/pkgconfig
	install -m 644 $(BUILD)/libnocturne.a $(DESTDIR)$(PREFIX)/lib/
	install -m 644 nocturne.h $(DESTDIR)$(PREFIX)/include/
	sed -e 's,@prefix@,$(PREFIX),g' -e 's,@version@,$(NC_VERSION),g' \
	    nocturne.pc.in > $(DESTDIR)$(PREFIX)/lib/pkgconfig/nocturne.pc
	@echo "installed to $(DESTDIR)$(PREFIX) (version $(NC_VERSION))"

clean:
	rm -rf $(BUILD)
