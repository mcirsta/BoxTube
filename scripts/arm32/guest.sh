#!/bin/bash
# Boots a 32-bit ARM Linux guest (QEMU "virt" board, Alpine armv7 kernel) whose RAM disk holds the harness and
# the files listed, runs the jobs and prints the console output. Inside WSL.
# Usage: bash scripts/arm32/guest.sh <jobs.txt> <file-or-dir>...      (paths relative to the repository root)
#   BT_MEM   guest RAM in MB (default 256)
#   BT_ICOUNT=1  count instructions instead of time: the guest clock advances 1 ns per instruction, so every
#                "ms" the guest reports is a million instructions (and sleeping is free)
#   BT_CPU   guest CPU (default cortex-a15; the Alpine kernel needs LPAE, which the Cortex-A8 lacks. The harness
#            itself is built for the Cortex-A8 and checked on one in user mode, scripts/arm32/run.sh)
set -euo pipefail
T="${BT_TOOLS:-$HOME/boxtube-arm}"; ROOT="$(cd "$(dirname "$0")/../.." && pwd)"; JOBS="$1"; shift
W="$T/guest"; rm -rf "$W"; mkdir -p "$W/root/bt" "$W/root/proc" "$W/root/dev" "$W/root/tmp"
"$T/zig/zig" cc -target arm-linux-musleabihf -mcpu=cortex_a8 -static -O2 "$ROOT/scripts/arm32/init.c" -o "$W/root/init"
cp "$ROOT/build/harness/bt-quickjs-ng-armv7-linux" "$W/root/bt/bt"; cp "$JOBS" "$W/root/bt/jobs.txt"
cd "$ROOT"; for f in "$@"; do mkdir -p "$W/root/bt/$(dirname "$f")"; cp -r "$f" "$W/root/bt/$(dirname "$f")/"; done
(cd "$W/root" && find . | bsdtar -cf - --format=newc --uid 0 --gid 0 -n -T - | gzip -1 > "$W/initrd.gz")
ICOUNT=(); [ "${BT_ICOUNT:-0}" = 1 ] && ICOUNT=(-icount shift=0,sleep=off)
L="$T/qemu/usr/share/qemu"
timeout "${BT_TIMEOUT:-1800}" "$T/qemu/usr/bin/qemu-system-arm" -L "$L" -M virt -cpu "${BT_CPU:-cortex-a15}" -m "${BT_MEM:-256}" -smp 1 \
  -kernel "$T/alpine/vmlinuz-lts" -initrd "$W/initrd.gz" -append "console=ttyAMA0 quiet rdinit=/init panic=-1" \
  -nodefaults -display none -serial stdio -no-reboot -monitor none "${ICOUNT[@]}" 2>&1 | tr -d '\r'
