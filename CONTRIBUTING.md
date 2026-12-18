# Contributing to Nocturne

Thanks for wanting to help. Nocturne is a small library on purpose: before
anything else, read the [ground rules](roadmap.md#ground-rules) in the
roadmap — plain C99, one public header, safe by default, every feature
ships with an example, a doc entry and tests. If a change breaks one of
those, it will not be merged no matter how good it looks.

## Getting started

```sh
git clone https://github.com/Faded-Dream-Project/Nocturne
cd Nocturne
make            # builds the library and all 14 examples
make check (and `make web` for the Emscripten build; needs the [Emscripten SDK](https://emscripten.org/) in PATH)      # builds and runs the test suite (uses Xvfb when headless)
```

On Debian/Ubuntu the build needs the X11 development headers:

```sh
sudo apt install build-essential libx11-dev libxcursor-dev libxrandr-dev \
     libxinerama-dev libxi-dev libxkbcommon-dev xvfb
```

Everything else is vendored under `third_party/` — no other setup.

## The rules that matter most

1. **One public header.** New API goes into `nocturne.h`, implementation
   into `src/`. Internal helpers stay in `src/nc_internal.h` and use the
   `nc__` prefix; nothing internal ever leaks into the public header.
2. **Safe by default.** Every public function must tolerate invalid
   handles, NULL where documented, and calls before `nc_open_window()` —
   without crashing. If you add a function, add a test for those cases
   (see `tests/test_core.c` for the pattern).
3. **Naming is the API.** Types `NcXxx`, functions `nc_xxx`, queries
   `nc_get_xxx`, setters `nc_set_xxx`, constants `NC_XXX`. Guessable
   names beat clever ones.
4. **Warnings are errors.** CI builds with
   `-Wall -Wextra -Wpedantic -Werror`. Code that warns does not merge.
5. **No new dependencies** without a written reason in
   `third_party/README.md`. Vendored only, minimal footprint.
6. **Before 1.0 the API can change**, but list every breaking change in
   `CHANGELOG.md` under `Unreleased` so FDGP games can migrate.

## What a good contribution looks like

- A new feature PR contains: the implementation, a doc entry in
  `nocturne.h` (the header comments *are* the API reference), an example
  in `examples/` if the feature is visible, and tests in `tests/`.
- Rendering is verified by pixel readback and audio by state machines —
  follow the existing tests; a test that only checks "does not crash" is
  a weak test.
- Keep diffs small and focused. One feature per PR. Reformatting
  unrelated files makes review impossible and will be rejected.
- Performance claims need numbers; attach a benchmark or a frame-time
  measurement.

## Development workflow

```sh
make check                      # run everything the CI runs
make check STRICT=1             # ...with -Wpedantic -Werror
make check CFLAGS='-fsanitize=address,undefined -fno-sanitize-recover=undefined -g -O1' \
          LDFLAGS='-fsanitize=address,undefined'
bash tests/run_tests.sh build   # re-run only the test programs
make check-amalg                # the single-TU build passes the same tests
make install PREFIX=/tmp/nc-install       # verify install + pkg-config:
PKG_CONFIG_PATH=/tmp/nc-install/lib/pkgconfig pkg-config --cflags --libs nocturne
```

Commits: short subject line in the imperative ("Add scissor clipping",
not "added scissor"), body explains *why* when it is not obvious.

## Reporting bugs

Use the issue templates (`.github/ISSUE_TEMPLATE/`). Include: what you
did (minimal repro code), what happened, what you expected, platform,
compiler, and the log output — Nocturne logs the reason for every failed
operation, so paste it.

## Licensing

By contributing you agree your work is released under Nocturne's zlib
license (see `LICENSE`). Do not copy code from other projects unless it
is public domain/CC0 or zlib-compatible, and say so in the PR.
