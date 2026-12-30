#!/bin/bash
# Builds the Linux player's test window (app/native-linux) into build/native-linux. With the system's Qt, FFmpeg, dav1d and PipeWire.
# Then: build/native-linux/boxtube_native --test video.mp4 audio.m4a
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S app/native-linux -B build/native-linux -G Ninja -DCMAKE_BUILD_TYPE="${TYPE:-RelWithDebInfo}"
cmake --build build/native-linux -j "${JOBS:-$(nproc)}"
