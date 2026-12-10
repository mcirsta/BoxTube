#!/bin/bash
# Runs the ARMv7 harness under qemu-arm (user mode) as a Cortex-A8. Usage: bash scripts/arm32/run.sh <harness args>
#   BT_ARCH=x64 runs the x86-64 Linux build natively instead. BT_QEMU_ARGS adds emulator options.
#   build/work/arm/run.env, when present, is sourced first (BT_HTTP_RELAY, BT_TZNAMES, ...).
T="${BT_TOOLS:-$HOME/boxtube-arm}"; ROOT="$(cd "$(dirname "$0")/../.." && pwd)"
[ -f "$ROOT/build/work/arm/run.env" ] && . "$ROOT/build/work/arm/run.env"
if [ "${BT_ARCH:-armv7}" = x64 ]; then exec "$ROOT/build/harness/bt-quickjs-ng-x64-linux" "$@"; fi
exec "$T/qemu/usr/bin/qemu-arm" -cpu cortex-a8 ${BT_QEMU_ARGS:-} "$ROOT/build/harness/bt-quickjs-ng-armv7-linux" "$@"
