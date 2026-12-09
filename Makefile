# Nocturne - build the library, examples and tests on Linux.
#
#   make            build libnocturne.a + all examples
#   make lib        build the library only
#   make examples   build the examples (implies lib)
#   make tests      build the test programs
#   make check      run the tests (uses $DISPLAY, falls back to xvfb)
#   make install    install to PREFIX (default /usr/local)
#   make clean      remove build/
#
# Everything is built with one command: `make`. Override CC or CFLAGS if
# needed; NC flags always include -Wall -Wextra for Nocturne's own code.
#
# Porting note: GLFW is compiled with -D_GLFW_X11 here. A Windows port would
# use -D_GLFW_WIN32 instead and link the Windows system libraries.

CC      ?= cc
AR      ?= ar
PREFIX  ?= /usr/local
BUILD   ?= build

# Nocturne's own code: strict C99, all warnings.
NC_FLAGS   = -std=c99 -Wall -Wextra -Wshadow -O2 -I. -Ithird_party/glfw/include -Ithird_party/stb -Ithird_party/miniaudio

# Vendored GLFW: platform selection define; warnings muted (not our code).
GLFW_FLAGS = -D_GLFW_X11 -w -O2 -Ithird_party/glfw/include -Ithird_party/glfw/src

# Libraries the vendored windowing code links against on Linux/X11.
LIBS = -lX11 -lXrandr -lXcursor -lXinerama -lXi -lxkbcommon -lpthread -ldl -lm

NC_SRC   := $(wildcard src/*.c)
GLFW_SRC := $(wildcard third_party/glfw/src/*.c)
NC_OBJ   := $(NC_SRC:src/%.c=$(BUILD)/nc/%.o)
GLFW_OBJ := $(GLFW_SRC:third_party/glfw/src/%.c=$(BUILD)/glfw/%.o)

# miniaudio implementation TU (includes stb_vorbis for OGG support).
MA_OBJ := $(BUILD)/miniaudio/miniaudio.o
MA_FLAGS = -w -O2 -Ithird_party/stb -Ithird_party/miniaudio

EXAMPLE_SRC := $(wildcard examples/*.c)
EXAMPLE_BIN := $(EXAMPLE_SRC:examples/%.c=$(BUILD)/examples/%)

TEST_SRC := $(wildcard tests/test_*.c)
TEST_BIN := $(TEST_SRC:tests/%.c=$(BUILD)/tests/%)

.PHONY: all lib examples tests check install clean

all: lib examples

lib: $(BUILD)/libnocturne.a

examples: $(EXAMPLE_BIN)

tests: $(TEST_BIN)

check: tests
	bash tests/run_tests.sh $(BUILD)

# The single archive bundles Nocturne + the vendored GLFW objects, so games
# only ever link -lnocturne (plus the system libraries above).
$(BUILD)/libnocturne.a: $(NC_OBJ) $(GLFW_OBJ) $(MA_OBJ)
	@mkdir -p $(BUILD)
	$(AR) rcs $@ $(NC_OBJ) $(GLFW_OBJ) $(MA_OBJ)

$(BUILD)/nc/%.o: src/%.c
	@mkdir -p $(BUILD)/nc
	$(CC) $(NC_FLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/glfw/%.o: third_party/glfw/src/%.c
	@mkdir -p $(BUILD)/glfw
	$(CC) $(GLFW_FLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/miniaudio/miniaudio.o: third_party/miniaudio/miniaudio.c
	@mkdir -p $(BUILD)/miniaudio
	$(CC) $(MA_FLAGS) $(CFLAGS) -c $< -o $@

$(BUILD)/examples/%: examples/%.c $(BUILD)/libnocturne.a
	@mkdir -p $(BUILD)/examples
	$(CC) $(NC_FLAGS) $(CFLAGS) $< $(BUILD)/libnocturne.a $(LDFLAGS) $(LIBS) -o $@

$(BUILD)/tests/%: tests/%.c $(BUILD)/libnocturne.a
	@mkdir -p $(BUILD)/tests
	$(CC) $(NC_FLAGS) $(CFLAGS) $< $(BUILD)/libnocturne.a $(LDFLAGS) $(LIBS) -o $@

install: lib
	install -d $(DESTDIR)$(PREFIX)/lib $(DESTDIR)$(PREFIX)/include
	install -m 644 $(BUILD)/libnocturne.a $(DESTDIR)$(PREFIX)/lib/
	install -m 644 nocturne.h $(DESTDIR)$(PREFIX)/include/
	@echo "installed to $(DESTDIR)$(PREFIX)"

clean:
	rm -rf $(BUILD)
