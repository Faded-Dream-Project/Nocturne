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
#   make install    install to PREFIX (default /usr/local) + pkg-config file
#   make clean      remove build/
#
# Everything is built with one command: `make`. Override CC or CFLAGS if
# needed; NC flags always include -Wall -Wextra for Nocturne's own code.
# STRICT=1 adds -Wpedantic -Werror (what CI enforces). AMALG=1 swaps the
# per-module objects for the single-TU nocturne_all.c build. PLATFORM
# selects the target: linux (default) or windows.
#
# On Debian/Ubuntu the cross compiler comes from:
#   sudo apt install gcc-mingw-w64-x86-64

CC      ?= cc
AR      ?= ar
PREFIX  ?= /usr/local
BUILD   ?= build

# Platform selection. GLFW compiles the sources for every platform and
# keeps only the one named by the define, so the same file list builds
# the X11 or the Win32 backend.
PLATFORM ?= linux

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
else
GLFW_PLATFORM_DEF = -D_GLFW_X11
# Libraries the vendored windowing code links against on Linux/X11.
LIBS = -lX11 -lXrandr -lXcursor -lXinerama -lXi -lxkbcommon -lpthread -ldl -lm
EXE =
endif

# Nocturne's own code: strict C99, all warnings.
NC_FLAGS   = -std=c99 -Wall -Wextra -Wshadow -O2 -I. -Ithird_party/glfw/include -Ithird_party/stb -Ithird_party/miniaudio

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
NC_OBJ   := $(NC_SRC:src/%.c=$(BUILD)/nc/%.o)
GLFW_OBJ := $(GLFW_SRC:third_party/glfw/src/%.c=$(BUILD)/glfw/%.o)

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

TEST_SRC := $(wildcard tests/test_*.c)
TEST_BIN := $(TEST_SRC:tests/%.c=$(BUILD)/tests/%$(EXE))

.PHONY: all lib examples tests check amalgamation check-amalg windows install clean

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

# Build the single-translation-unit archive (nocturne_all.c + vendored
# GLFW + miniaudio). A game links against it exactly like libnocturne.a.
amalgamation: $(BUILD)/libnocturne_all.a

# Run the whole test suite against the amalgamation build.
check-amalg: amalgamation
	$(MAKE) AMALG=1 STRICT=$(STRICT) BUILD=$(BUILD)-amalg check

# The single archive bundles Nocturne + the vendored GLFW objects, so games
# only ever link -lnocturne (plus the system libraries above).
$(BUILD)/libnocturne.a: $(NC_OBJ) $(GLFW_OBJ) $(MA_OBJ)
	@mkdir -p $(BUILD)
	$(AR) rcs $@ $(NC_OBJ) $(GLFW_OBJ) $(MA_OBJ)

# Same, but Nocturne's code comes from the one-TU object.
$(BUILD)/libnocturne_all.a: $(AMALG_OBJ) $(GLFW_OBJ) $(MA_OBJ)
	@mkdir -p $(BUILD)
	$(AR) rcs $@ $(AMALG_OBJ) $(GLFW_OBJ) $(MA_OBJ)

$(BUILD)/nc/%.o: src/%.c
	@mkdir -p $(BUILD)/nc
	$(CC) $(NC_FLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/nc/nocturne_all.o: nocturne_all.c $(NC_SRC) $(wildcard src/*.h)
	@mkdir -p $(BUILD)/nc
	$(CC) $(NC_FLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/glfw/%.o: third_party/glfw/src/%.c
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
NC_VERSION := $(shell sed -n 's/^#define NC_VERSION_STRING "\(.*\)"/\1/p' nocturne.h)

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
