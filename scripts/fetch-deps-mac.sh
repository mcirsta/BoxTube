#!/bin/bash
# Fetches what the macOS build needs, all inside the project (tools/, third_party/, engines/: not committed).
# Usage: scripts/fetch-deps-mac.sh [tools] [qt] [libs] [media] [quickjs]   (default: everything, side by side)
set -euo pipefail
cd "$(dirname "$0")/.."
ROOT=$PWD; DL=$ROOT/third_party/_dl; PY=$ROOT/tools/venv/bin
mkdir -p "$DL" engines tools
get() { [ -s "$DL/$2" ] || { curl -fsSL --retry 3 -o "$DL/$2.tmp" "$1" && mv "$DL/$2.tmp" "$DL/$2"; }; }   # url, file name
sha() { echo "$2  $DL/$1" | shasum -a 256 -c - >/dev/null || { echo "wrong checksum: $1" >&2; exit 1; }; }
unpack() { [ -d "$2" ] || { mkdir -p "$2.tmp" && tar -xf "$DL/$1" -C "$2.tmp" --strip-components 1 && mv "$2.tmp" "$2"; }; }
at_commit() { [ "$(git -C "$1" rev-parse HEAD | cut -c1-${#2})" = "$2" ] || { echo "$1 is not at $2" >&2; exit 1; }; }

venv() { [ -x "$PY/meson" ] || { python3 -m venv tools/venv && "$PY/pip" install -q --disable-pip-version-check meson ninja aqtinstall; }; }
do_tools() {   # NASM: the assembler of FFmpeg and dav1d on Intel
  get https://www.nasm.us/pub/nasm/releasebuilds/3.02/nasm-3.02.tar.xz nasm-3.02.tar.xz
  unpack nasm-3.02.tar.xz tools/nasm-src
  [ -x tools/nasm/bin/nasm ] || (cd tools/nasm-src && ./configure --prefix="$ROOT/tools/nasm" >/dev/null && make -j3 nasm ndisasm >/dev/null && mkdir -p "$ROOT/tools/nasm/bin" && cp nasm "$ROOT/tools/nasm/bin/")
}
do_qt() { [ -d tools/Qt/6.12.1/macos ] || "$PY/aqt" install-qt mac desktop 6.12.1 clang_64 -m qtimageformats -O tools/Qt; }
do_libs() {
  get https://github.com/curl/curl/releases/download/curl-8_24_0/curl-8.24.0.tar.xz curl.tar.xz && unpack curl.tar.xz third_party/curl-8.24.0
  get https://github.com/Mbed-TLS/mbedtls/releases/download/mbedtls-4.3.0/mbedtls-4.3.0.tar.bz2 mbedtls.tar.bz2 && unpack mbedtls.tar.bz2 third_party/mbedtls-4.3.0
  get https://github.com/google/brotli/archive/refs/tags/v1.2.1.tar.gz brotli.tar.gz && unpack brotli.tar.gz third_party/brotli-1.2.1
  get https://github.com/nghttp2/nghttp2/releases/download/v1.71.0/nghttp2-1.71.0.tar.xz nghttp2.tar.xz && unpack nghttp2.tar.xz third_party/nghttp2-1.71.0
}
do_media() {   # reading the files and the software decoders of app/native-mac; joining for downloads
  [ -d third_party/ffmpeg ] || git clone -q --depth 1 --branch meson-9.0 https://gitlab.freedesktop.org/gstreamer/meson-ports/ffmpeg.git third_party/ffmpeg
  at_commit third_party/ffmpeg 7bf528d53d51e54ffa1682d5e0655b53cceea8f5
  get https://downloads.videolan.org/pub/videolan/dav1d/1.5.5/dav1d-1.5.5.tar.xz dav1d.tar.xz
  sha dav1d.tar.xz ca96b1d0ba3f01f55de7231d775892b64994ba061aaeeaaa4f662a390b3abf9e
  unpack dav1d.tar.xz third_party/dav1d-1.5.5
  get https://downloads.sourceforge.net/project/lame/lame/3.100/lame-3.100.tar.gz lame.tar.gz   # MP3 downloads: macOS has no MP3 encoder
  sha lame.tar.gz ddfe36cab873794038ae2c1210557ad34857a4b6bdc515785d1da9e175b1da1e
  unpack lame.tar.gz third_party/lame-3.100
  get https://raw.githubusercontent.com/webmproject/libwebp/v1.6.0/COPYING libwebp-COPYING   # inside Qt's WebP plugin; for scripts/package-mac.sh
}
do_quickjs() {
  [ -d engines/quickjs-ng ] || git clone -q --depth 1 --branch v0.18.0 https://github.com/quickjs-ng/quickjs engines/quickjs-ng
  at_commit engines/quickjs-ng d7215b0ad3fc2c562e8317fd9bca058fd4863804
}
venv
[ $# -gt 0 ] || set -- tools qt libs media quickjs
pids=(); names=()
for p in "$@"; do ( "do_$p" ) & pids+=($!); names+=("$p"); done
bad=0
for i in "${!pids[@]}"; do if wait "${pids[$i]}"; then echo "${names[$i]}: ready"; else echo "${names[$i]}: FAILED"; bad=1; fi; done
exit $bad
