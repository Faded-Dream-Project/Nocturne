#!/bin/bash
# Run Nocturne's test programs. Tries, in order:
#   1. the current $DISPLAY
#   2. xvfb-run (needs xauth)
#   3. a manually started Xvfb
#
# Usage: run_tests.sh [build-dir] [single-test-name]
set -u

BUILD="${1:-build}"
ONLY="${2:-}"
cd "$(dirname "$0")/.."

run_one()
{
    if [ -n "${DISPLAY:-}" ]; then
        "$@"
    elif command -v xvfb-run >/dev/null 2>&1 && command -v xauth >/dev/null 2>&1; then
        xvfb-run -a "$@"
    elif command -v Xvfb >/dev/null 2>&1; then
        local D=97
        while [ -e "/tmp/.X11-unix/X$D" ]; do D=$((D + 1)); done
        Xvfb ":$D" -screen 0 1280x1024x24 >/dev/null 2>&1 &
        local PID=$!
        sleep 0.5
        DISPLAY=":$D" "$@"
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
