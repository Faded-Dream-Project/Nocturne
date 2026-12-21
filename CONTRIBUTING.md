# Contributing to Nocturne

Thanks for wanting to help. Nocturne is a small library on purpose: before
anything else, read the [ground rules](docs/roadmap.md#ground-rules) in the
roadmap — plain C99, one public header, safe by default, every feature
ships with an example, a doc entry and tests. If a change breaks one of
those, it will not be merged no matter how good it looks.

## Language policy

Write the core library, public API, examples and tests in plain C99.
Use another language only when a platform or tool requires it. Keep each
exception isolated and explain why it is needed in the pull request.
For example, the Apple hosts use Objective-C to call native APIs, and
the optional iOS ANGLE build uses the C++ linker for ANGLE. The core
must build without a C++ compiler.

## Getting started

```sh
git clone https://github.com/Faded-Dream-Project/Nocturne
cd Nocturne
make help       # list build targets
make            # build the desktop library and examples
make check      # build and run the native tests
```

See the [build instructions](README.md#building) for platform dependencies.
Install `xvfb` for headless Linux tests.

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
7. **Driver operations are backend-facing API.** Adding an entry to
   `src/nc_gfx_api.h` re-generates `NcGfxDriver`, and every backend must
   fill it. `platform/gpu/renderer.c` declares each `native_*` symbol at
   the table and references them in `nc__native_ops[]`, so a missing
   implementation fails at compile or at link of any binary (CI builds
   examples per backend). A new op therefore lands **in the same commit**
   as either its native implementation or an explicit stub that logs once
   and degrades honestly (see `native_begin_shadow_pass`). The GL backend
   (`src/nc_gl_device.c` + the module that owns the feature) implements the
   op the same commit as well. Never ship a null pointer or a link error.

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
make check                      # run the native suite
make check STRICT=1             # ...with -Wpedantic -Werror
make check CFLAGS='-fsanitize=address,undefined -fno-sanitize-recover=undefined -g -O1' \
          LDFLAGS='-fsanitize=address,undefined'
bash tests/run_tests.sh         # re-run only the test programs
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
