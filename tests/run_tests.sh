#!/bin/bash
# Run Nocturne's test programs. Tries, in order:
#   1. on macOS: directly (the WindowServer is always there)
#   2. $WAYLAND_DISPLAY set: directly against that compositor
#   3. the current $DISPLAY
#   4. xvfb-run (needs xauth)
#   5. a manually started Xvfb
#
# Usage: run_tests.sh [build-dir] [single-test-name]
#
# Set NC_TEST_WRAPPER to run every test through a command, e.g.:
#   NC_TEST_WRAPPER="valgrind --error-exitcode=99" bash tests/run_tests.sh
set -u

platform=linux
if [[ $(uname -s) == Darwin ]]; then platform=macos; fi
if [[ $(uname -s) == MINGW* || $(uname -s) == MSYS* ]]; then platform=windows; fi
BUILD="${1:-build/$platform}"
ONLY="${2:-}"
cd "$(dirname "$0")/.."

# Optional wrapper around each test binary. Split on spaces; meant for
# simple commands like "valgrind --error-exitcode=99".
WRAP="${NC_TEST_WRAPPER:-}"

run_one()
{
    if [ "$(uname -s)" = "Darwin" ] || [ "$platform" = "windows" ]; then
        # macOS has no $DISPLAY and no Xvfb, but the WindowServer runs
        # every GUI app - including GLFW windows - directly. Windows
        # likewise needs no DISPLAY: GLFW/Win32 opens real windows
        # (GitHub-hosted runners have a desktop session), and the GL
        # driver is whatever opengl32.dll the loader finds (the system
        # one, or Mesa's llvmpipe placed next to the tests).
        # shellcheck disable=SC2086
        if [ -n "$WRAP" ]; then $WRAP "$@"; else "$@"; fi
    elif [ -n "${WAYLAND_DISPLAY:-}" ]; then
        # A Wayland compositor socket exists (e.g. weston headless):
        # run against it; DISPLAY stays unset so nothing falls back to
        # XWayland - the tests must exercise the Wayland path itself.
        # shellcheck disable=SC2086
        if [ -n "$WRAP" ]; then $WRAP "$@"; else "$@"; fi
    elif [ -n "${DISPLAY:-}" ]; then
        # shellcheck disable=SC2086
        if [ -n "$WRAP" ]; then $WRAP "$@"; else "$@"; fi
    elif command -v xvfb-run >/dev/null 2>&1 && command -v xauth >/dev/null 2>&1; then
        # shellcheck disable=SC2086
        if [ -n "$WRAP" ]; then xvfb-run -a $WRAP "$@"; else xvfb-run -a "$@"; fi
    elif command -v Xvfb >/dev/null 2>&1; then
        local D=97
        while [ -e "/tmp/.X11-unix/X$D" ]; do D=$((D + 1)); done
        Xvfb ":$D" -screen 0 1280x1024x24 >/dev/null 2>&1 &
        local PID=$!
        sleep 0.5
        # shellcheck disable=SC2086
        DISPLAY=":$D" $WRAP "$@"
        local RC=$?
        kill "$PID" 2>/dev/null
        wait "$PID" 2>/dev/null
        return $RC
    else
        echo "no display and no Xvfb; set DISPLAY or install xvfb" >&2
        return 1
    fi
}

FAILED=0
FOUND=0
for t in "$BUILD"/tests/test_*; do
    [ -x "$t" ] || continue
    if [ -n "$ONLY" ] && [ "$(basename "$t")" != "$ONLY" ]; then continue; fi
    FOUND=1
    echo "== $(basename "$t")"
    run_one "$t" || FAILED=1
done

if [ "$FOUND" -eq 0 ]; then
    echo "no tests found in $BUILD/tests" >&2
    exit 1
fi

if [ "$FAILED" -eq 0 ]; then
    echo "ALL TESTS PASSED"
else
    echo "SOME TESTS FAILED"
fi
exit "$FAILED"
