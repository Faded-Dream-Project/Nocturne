# Nocturne | make help lists the common targets.
# STRICT=1 enables pedantic warnings as errors. V=1 shows compiler commands.
# BUILD overrides the output directory for a single platform.
CC      ?= cc
AR      ?= ar
PREFIX  ?= /usr/local
CROSS   ?= x86_64-w64-mingw32
HOST    := $(shell uname -s | grep -q Darwin && echo macos || echo linux)
CUSTOM_BUILD := $(strip $(PLATFORM) $(BUILD) $(AMALG))
PLATFORM ?= $(HOST)
GRAPHICS ?= default
PROFILE := $(if $(filter-out default,$(GRAPHICS)),/$(GRAPHICS))
BUILD ?= build/$(PLATFORM)$(PROFILE)$(if $(filter 1,$(PANGO)),/pango)$(if $(filter 1,$(SDL3)),/sdl3)$(if $(filter 1,$(AMALG)),/amalg)
OBJ := $(BUILD)/objects
Q := $(if $(filter 1,$(V)),,@)

# Each platform block below is self-contained (no `else ifeq` chains:
# Apple still ships GNU make 3.81), and a typo in PLATFORM is an error
# instead of silently building Linux.

ifeq ($(PLATFORM),windows)
CC       = $(CROSS)-gcc
AR       = $(CROSS)-ar
GLFW_PLATFORM_DEF = -D_GLFW_WIN32
# Windows system libraries: OpenGL (WGL), GDI/user32 (windows), shell32,
# IMM/OLE (GLFW clipboard), winmm (joystick/time), WASAPI (miniaudio).
LIBS = -lopengl32 -lgdi32 -luser32 -lshell32 -limm32 -lole32 -loleaut32 -luuid -lwinmm
# Fully static binaries: no MinGW runtime DLLs (libgcc/libwinpthread)
# to ship next to the game. The exe link rules repeat the static flags so
# a caller-supplied LDFLAGS=... cannot accidentally drop them and produce
# binaries that die with 0xC0000135 on a machine without MinGW runtimes.
LDFLAGS += -static
EXE = .exe
WIN_STATIC = -static -static-libgcc
endif

ifeq ($(PLATFORM),web)
CC = emcc
AR = emar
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

ifeq ($(SDL3),1)
NC_FLAGS += -DNC_SDL3 $(shell pkg-config --cflags sdl3)
LIBS += $(shell pkg-config --libs sdl3)
endif

ifeq ($(PANGO),1)
NC_FLAGS += -DNC_PANGO $(shell pkg-config --cflags pangocairo)
LIBS += $(shell pkg-config --libs pangocairo)
endif

# Separate outputs prevent reusing objects from a different GL profile.
ifeq ($(GRAPHICS),gles3)
NC_FLAGS += -DNC_GLES3
endif
ifeq ($(GRAPHICS),gl33)
NC_FLAGS += -DNC_GL33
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
NC_OBJ   := $(NC_SRC:src/%.c=$(OBJ)/nc/%.o)
GLFW_OBJ := $(GLFW_SRC:third_party/glfw/src/%.c=$(OBJ)/glfw/%.o)

# GLFW's Cocoa backend is written in Objective-C (cocoa_*.m,
# nsgl_context.m); only macOS compiles them, with the same muted flags.
ifeq ($(PLATFORM),macos)
GLFW_M_SRC := $(wildcard third_party/glfw/src/*.m)
else
GLFW_M_SRC :=
endif
GLFW_MOBJ := $(GLFW_M_SRC:third_party/glfw/src/%.m=$(OBJ)/glfw/%.o)

# Amalgamation: all of Nocturne compiled as one translation unit
# (nocturne_all.c). With AMALG=1 the library archive is built from that
# single object instead of the per-module objects, so `make check AMALG=1`
# runs the full test suite against the single-TU build.
AMALG_OBJ := $(OBJ)/nc/nocturne_all.o
ifeq ($(AMALG),1)
NC_OBJ    := $(AMALG_OBJ)
endif

# miniaudio implementation TU (includes stb_vorbis for OGG support).
MA_OBJ := $(OBJ)/miniaudio/miniaudio.o
MA_FLAGS = -w -O2 -Ithird_party/stb -Ithird_party/miniaudio

EXAMPLE_SRC := $(wildcard examples/*.c)
EXAMPLE_BIN := $(EXAMPLE_SRC:examples/%.c=$(BUILD)/examples/%$(EXE))

ifeq ($(PLATFORM),web)
# Web pages sit flat in build/web/, next to the playground index.
EXAMPLE_BIN := $(EXAMPLE_SRC:examples/%.c=$(BUILD)/%.html)
endif

TEST_SRC := $(wildcard tests/test_*.c)
TEST_BIN := $(TEST_SRC:tests/%.c=$(BUILD)/tests/%$(EXE))

# Only the default Linux build fans out. Cross-builds, custom directories
# and explicitly selected graphics profiles stay on their selected platform.
.DEFAULT_GOAL := all
.PHONY: all help linux windows web android lib examples tests check amalgamation check-amalg install clean

all: lib examples
ifeq ($(PLATFORM),linux)
ifeq ($(CUSTOM_BUILD)$(filter 1,$(PANGO) $(SDL3))$(GRAPHICS),default)
ifneq ($(shell command -v $(CROSS)-gcc 2>/dev/null),)
all: windows
else
all:
	@echo "Linux built. For Windows examples install gcc-mingw-w64-x86-64 and run make windows."
endif
endif
endif

help:
	@printf '%s\n' \
	  'make           Linux and Windows on Linux with MinGW, native elsewhere' \
	  'make linux     Linux library and examples' \
	  'make windows   Windows library and .exe examples via MinGW' \
	  'make android   One debug APK (GAME=examples/19_touch.c ABI=arm64-v8a)' \
	  'make web       WebAssembly examples and playground' \
	  'make lib       Native static library only' \
	  'make physics   Build optional libnocturne_physics.a and core' \
	  'make check-physics  Run the 2D physics tests' \
	  'make check     Build and run native tests' \
	  'make clean     Remove the generated build/ directory' \
	  'V=1            Show compiler and linker commands'

ifeq ($(PLATFORM),linux)
linux: lib examples
else
linux:
	$(MAKE) PLATFORM=linux lib examples
endif

windows:
	@command -v $(CROSS)-gcc >/dev/null || { echo "Install gcc-mingw-w64-x86-64 to build Windows examples."; exit 1; }
	$(Q)$(MAKE) --no-print-directory PLATFORM=windows CC=$(CROSS)-gcc AR=$(CROSS)-ar lib examples

lib: $(BUILD)/libnocturne.a

.PHONY: physics check-physics
physics: lib $(BUILD)/libnocturne_physics.a

$(BUILD)/libnocturne_physics.a: physics/nc_physics.c nocturne.h
	@mkdir -p $(OBJ)/physics
	$(Q)$(CC) $(NC_FLAGS) $(CFLAGS) -c $< -o $(OBJ)/physics/nc_physics.o
	$(Q)$(AR) rcs $@ $(OBJ)/physics/nc_physics.o

$(BUILD)/physics/test_physics$(EXE): physics/test_physics.c $(BUILD)/libnocturne_physics.a $(BUILD)/libnocturne.a
	@mkdir -p $(@D)
	$(Q)$(CC) $(NC_FLAGS) $(CFLAGS) $^ $(LDFLAGS) $(WIN_STATIC) $(LIBS) -o $@

check-physics: $(BUILD)/physics/test_physics$(EXE)
	$<

examples: $(EXAMPLE_BIN)

tests: $(TEST_BIN)

check: tests
	bash tests/run_tests.sh $(BUILD)

# Package one game. The Python helper discovers system-installed Android tools.
GAME ?= examples/19_touch.c
ABI ?= arm64-v8a
android:
	@python3 platform/android/build.py --debug-sign --game "$(GAME)" --abi "$(ABI)"

WEB_DIR := build/web
web:
	$(Q)$(MAKE) --no-print-directory PLATFORM=web CC=emcc AR=emar BUILD=$(WEB_DIR) $(WEB_DIR)/index.html

# Link one example as a browser page: library + ASYNCIFY/WebGL2 flags
# (the LDFLAGS in the web branch above) + the Nocturne canvas shell.
ifeq ($(PLATFORM),web)
WEB_ASSET_PAGES := $(addprefix $(WEB_DIR)/,21_handles.html 33_iqm.html 36_orbit.html 37_island.html)
$(WEB_ASSET_PAGES): LDFLAGS += --embed-file examples/assets
$(WEB_ASSET_PAGES): examples/example_assets.h $(wildcard examples/assets/*)
$(addprefix $(WEB_DIR)/,26_pbr_shadow.html 29_spot_shadow.html 30_shadow_verify.html 31_csm.html): examples/shadow_check.h
$(WEB_DIR)/%.html: examples/%.c $(BUILD)/libnocturne.a web/shell.html src/nc_webg.js
	@mkdir -p $(WEB_DIR)
	$(Q)$(CC) $(NC_FLAGS) $< $(BUILD)/libnocturne.a $(LDFLAGS) $(LIBS) \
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
	$(MAKE) AMALG=1 STRICT=$(STRICT) BUILD=$(BUILD)/amalg check

# The single archive bundles Nocturne + the vendored GLFW objects, so games
# only ever link -lnocturne (plus the system libraries above).
$(BUILD)/libnocturne.a: $(NC_OBJ) $(GLFW_OBJ) $(GLFW_MOBJ) $(MA_OBJ)
	@mkdir -p $(BUILD)
	@echo "  AR  $@"
	$(Q)$(AR) rcs $@ $(NC_OBJ) $(GLFW_OBJ) $(GLFW_MOBJ) $(MA_OBJ)

# Same, but Nocturne's code comes from the one-TU object.
$(BUILD)/libnocturne_all.a: $(AMALG_OBJ) $(GLFW_OBJ) $(GLFW_MOBJ) $(MA_OBJ)
	@mkdir -p $(BUILD)
	@echo "  AR  $@"
	$(Q)$(AR) rcs $@ $(AMALG_OBJ) $(GLFW_OBJ) $(GLFW_MOBJ) $(MA_OBJ)

$(OBJ)/nc/%.o: src/%.c nocturne.h
	@mkdir -p $(OBJ)/nc
	$(Q)$(CC) $(NC_FLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ)/nc/nocturne_all.o: nocturne_all.c nocturne.h $(NC_SRC) $(wildcard src/*.h)
	@mkdir -p $(OBJ)/nc
	$(Q)$(CC) $(NC_FLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ)/glfw/%.o: third_party/glfw/src/%.c
	@mkdir -p $(OBJ)/glfw
	$(Q)$(CC) $(GLFW_FLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ)/glfw/%.o: third_party/glfw/src/%.m
	@mkdir -p $(OBJ)/glfw
	$(Q)$(CC) $(GLFW_FLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

$(OBJ)/miniaudio/miniaudio.o: third_party/miniaudio/miniaudio.c
	@mkdir -p $(OBJ)/miniaudio
	$(Q)$(CC) $(MA_FLAGS) $(CFLAGS) -MMD -MP -c $< -o $@

# Keep asset-backed examples runnable from outside the repository root.
ASSET_EXAMPLES := $(addprefix $(BUILD)/examples/,$(addsuffix $(EXE),21_handles 33_iqm 36_orbit 37_island))
$(ASSET_EXAMPLES): examples/example_assets.h | $(BUILD)/examples/assets/.stamp
$(BUILD)/examples/assets/.stamp: $(wildcard examples/assets/*)
	@mkdir -p $(@D)
	$(Q)cp -R examples/assets/. $(@D)/
	@touch $@

$(addprefix $(BUILD)/examples/,$(addsuffix $(EXE),26_pbr_shadow 29_spot_shadow 30_shadow_verify 31_csm)): examples/shadow_check.h
$(BUILD)/examples/%$(EXE): examples/%.c $(BUILD)/libnocturne.a
	@mkdir -p $(BUILD)/examples
	@echo "  LD  $@"
	$(Q)$(CC) $(NC_FLAGS) $(CFLAGS) $< $(BUILD)/libnocturne.a $(LDFLAGS) $(WIN_STATIC) $(LIBS) -o $@

$(BUILD)/tests/%$(EXE): tests/%.c $(BUILD)/libnocturne.a
	@mkdir -p $(BUILD)/tests
	@echo "  LD  $@"
	$(Q)$(CC) $(NC_FLAGS) $(CFLAGS) $< $(BUILD)/libnocturne.a $(LDFLAGS) $(WIN_STATIC) $(LIBS) -o $@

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
	    -e 's,@system_libs@,$(LIBS),g' nocturne.pc.in > $(DESTDIR)$(PREFIX)/lib/pkgconfig/nocturne.pc
	@echo "installed to $(DESTDIR)$(PREFIX) (version $(NC_VERSION))"

# Clean the project tree only. A custom BUILD may point outside the checkout.
clean:
	$(RM) -r build

-include $(wildcard $(OBJ)/*/*.d)
