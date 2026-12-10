#!/bin/bash
# Builds QuickJS-NG and the harness for Linux with the Zig cross compiler (static, musl), inside WSL.
# Usage: bash scripts/arm32/build.sh [armv7|x64] [extra C flags]
#   armv7: arm-linux-musleabihf, -mcpu=cortex_a8 (ARMv7-A, VFPv3 + NEON, no integer divide: the Apple A4's core)
#   x64:   x86_64-linux-musl (to tell port problems from ARM problems)
# Output: build/harness/bt-quickjs-ng-<arch>-linux  (objects in $BT_TOOLS/build/<arch>)
set -euo pipefail
ARCH="${1:-armv7}"; EXTRA="${2:-}"
ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; T="${BT_TOOLS:-$HOME/boxtube-arm}"; ZIG="$T/zig/zig"
case "$ARCH" in
  armv7) TARGET="-target arm-linux-musleabihf -mcpu=cortex_a8" ;;
  x64)   TARGET="-target x86_64-linux-musl" ;;
  *) echo "unknown arch $ARCH" >&2; exit 1 ;;
esac
B="$T/build/$ARCH"; mkdir -p "$B" "$ROOT/build/harness"
Q="$ROOT/engines/quickjs-ng"; S="$ROOT/harness/native"
CF="-O2 -DNDEBUG -D_GNU_SOURCE -fno-sanitize=undefined $EXTRA"
for f in dtoa libregexp libunicode quickjs; do
  [ "$B/$f.o" -nt "$Q/$f.c" ] || $ZIG cc $TARGET $CF -c "$Q/$f.c" -o "$B/$f.o" &
done
wait
for f in main platform_posix adapter_quickjs; do
  $ZIG c++ $TARGET $CF -std=c++17 -I"$S" -I"$Q" -c "$S/$f.cpp" -o "$B/$f.o" &
done
wait
OUT="$ROOT/build/harness/bt-quickjs-ng-$ARCH-linux"
$ZIG c++ $TARGET -static -O2 -s "$B"/*.o -o "$OUT" -lpthread
command -v llvm-size >/dev/null && llvm-size "$B"/*.o "$OUT" | awk '{print $1, $2, $3, $NF}'
ls -la "$OUT" | awk '{print $5, $9}'; file "$OUT" 2>/dev/null | cut -d, -f1-3 || true
