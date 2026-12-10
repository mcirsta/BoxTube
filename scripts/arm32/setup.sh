#!/bin/bash
# ARM32 tooling for the BoxTube harness, run inside WSL (Arch Linux x86-64). No root needed: everything goes to
# $BT_TOOLS (default ~/boxtube-arm), on the Linux file system because NTFS loses symlinks and is slow.
#   zig      cross compiler (clang + musl + libc++ for arm-linux-musleabihf)        ziglang.org
#   qemu     qemu-arm (user mode) and qemu-system-arm, unpacked from Arch packages   geo.mirror.pkgbuild.com
#   alpine   armv7 netboot kernel and initramfs for the 256 MB guest                 dl-cdn.alpinelinux.org
# Usage: bash scripts/arm32/setup.sh
set -euo pipefail
T="${BT_TOOLS:-$HOME/boxtube-arm}"; mkdir -p "$T/dl" "$T/qemu" "$T/alpine"; cd "$T"
ZIG=0.17.1
if [ ! -x "$T/zig/zig" ]; then
  curl -fL -o dl/zig.tar.xz "https://ziglang.org/download/$ZIG/zig-x86_64-linux-$ZIG.tar.xz"
  mkdir -p zig && tar -xJf dl/zig.tar.xz -C zig --strip-components=1
fi
M=https://geo.mirror.pkgbuild.com/extra/os/x86_64
curl -fsL "$M/" -o dl/index.html
for p in qemu-user qemu-system-arm qemu-system-arm-firmware; do
  f=$(grep -o "href=\"$p-[0-9][^\"]*-x86_64\.pkg\.tar\.zst\"" dl/index.html | head -1 | cut -d'"' -f2)
  [ -n "$f" ] || { echo "package $p not found on the mirror" >&2; exit 1; }
  [ -f "dl/$f" ] || curl -fL -o "dl/$f" "$M/$f"
  tar --zstd -xf "dl/$f" -C qemu --exclude='.[A-Z]*'
  echo "$p: $f $(stat -c %s "dl/$f") bytes"
done
A=https://dl-cdn.alpinelinux.org/alpine/latest-stable/releases/armv7/netboot
for f in vmlinuz-lts initramfs-lts; do [ -f "alpine/$f" ] || curl -fL -o "alpine/$f" "$A/$f"; done
"$T/zig/zig" version
"$T/qemu/usr/bin/qemu-arm" --version | head -1
"$T/qemu/usr/bin/qemu-system-arm" --version | head -1
ls -la alpine dl | awk '{print $5, $9}'
