#!/bin/bash
# Builds the app into build/desktop-linux/boxtube. scripts/fetch-deps-linux.sh first. More CMake options can be given.
# To install: cmake --install build/desktop-linux --prefix ~/.local
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S app/desktop -B "${OUT:-build/desktop-linux}" -G Ninja -DCMAKE_BUILD_TYPE="${TYPE:-RelWithDebInfo}" "$@"
cmake --build "${OUT:-build/desktop-linux}" -j "${JOBS:-$(nproc)}"
