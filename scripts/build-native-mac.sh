#!/bin/bash
# Builds the test app and the checks of the macOS player (app/native-mac) into build/native-mac, to be run from there.   JOBS=<n> (default 4)
set -euo pipefail
cd "$(dirname "$0")/.."
export PATH=$PWD/tools/venv/bin:$PATH
B=build/native-mac; mkdir -p $B
cmake -S app/native-mac -B $B -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="${QTDIR:-$PWD/tools/Qt/6.12.1/macos}" >$B/configure.log 2>&1 || { cat $B/configure.log; exit 1; }
cmake --build $B -j "${JOBS:-4}"
echo "built $PWD/$B/BoxTubeNative.app"
