#!/bin/sh
# Regenerate the Wayland protocol bindings GLFW's wl_*.c sources
# include (third_party/glfw/src/*-client-protocol*.h). The outputs are
# committed; run this only when moving to newer protocol versions.
#
# Needs: wayland-scanner (libwayland-bin on Debian/Ubuntu), the core
# wayland.xml (usually /usr/share/wayland/wayland.xml) and the
# wayland-protocols package (/usr/share/wayland-protocols).
#
# The committed files were generated from wayland 1.23.1 and
# wayland-protocols 1.44 (Debian trixie); see third_party/README.md.
set -e

DST="$(dirname "$0")/../third_party/glfw/src"
WP="${WAYLAND_PROTOCOLS_DIR:-/usr/share/wayland-protocols}"
CORE="${WAYLAND_XML:-/usr/share/wayland/wayland.xml}"

gen()
{
    wayland-scanner client-header "$1" "$DST/$2-client-protocol.h"
    wayland-scanner public-code  "$1" "$DST/$2-client-protocol-code.h"
    echo "  $2"
}

gen "$CORE" wayland
gen "$WP/stable/xdg-shell/xdg-shell.xml" xdg-shell
gen "$WP/stable/viewporter/viewporter.xml" viewporter
gen "$WP/staging/fractional-scale/fractional-scale-v1.xml" fractional-scale-v1
gen "$WP/staging/xdg-activation/xdg-activation-v1.xml" xdg-activation-v1
gen "$WP/unstable/xdg-decoration/xdg-decoration-unstable-v1.xml" xdg-decoration-unstable-v1
gen "$WP/unstable/relative-pointer/relative-pointer-unstable-v1.xml" relative-pointer-unstable-v1
gen "$WP/unstable/pointer-constraints/pointer-constraints-unstable-v1.xml" pointer-constraints-unstable-v1
gen "$WP/unstable/idle-inhibit/idle-inhibit-unstable-v1.xml" idle-inhibit-unstable-v1

echo "regenerated $(ls "$DST" | grep -c 'client-protocol') protocol files (expect 18)"
