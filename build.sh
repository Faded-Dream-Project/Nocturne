#!/bin/sh
# One-command build: library + all examples. Extra arguments are passed to
# make (e.g. ./build.sh clean, ./build.sh tests).
set -e
cd "$(dirname "$0")"
make -j"$(nproc 2>/dev/null || echo 1)" "$@"
