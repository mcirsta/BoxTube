#!/bin/bash
# Fetches what the Linux build needs and the system does not have: QuickJS-NG's source, at the version of the other systems.
# The rest is the system's: Qt 6.5 or later (with its private headers), FFmpeg, dav1d, curl, PipeWire, libva, libdrm, Wayland (and wayland-protocols), EGL,
# SQLite, OpenSSL, libsecret. (The Arch package takes the installed QuickJS-NG too: packaging/arch.)
set -euo pipefail
cd "$(dirname "$0")/.."
[ -d engines/quickjs-ng ] || git clone -q --depth 1 --branch v0.18.0 https://github.com/quickjs-ng/quickjs engines/quickjs-ng
[ "$(git -C engines/quickjs-ng rev-parse HEAD)" = d7215b0ad3fc2c562e8317fd9bca058fd4863804 ] || { echo "engines/quickjs-ng is not v0.18.0" >&2; exit 1; }
