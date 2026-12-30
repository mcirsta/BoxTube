#!/bin/bash
# Builds the third-party libraries for macOS into build/third_party (counterpart of the build-*-win.cmd scripts).
# Usage: scripts/build-deps-mac.sh [net] [quickjs] [media] [dav1d]   (default: everything, side by side)
# Run scripts/fetch-deps-mac.sh first. Logs: logs/deps-<part>.log.   JOBS=<n>: compilers per part (default 2).
# ARCH=arm64 or x86_64: for the other kind of Mac, into build/third_party-<arch> (logs with the same ending).
set -euo pipefail
cd "$(dirname "$0")/.."
HOST=$(uname -m); ARCH=${ARCH:-$HOST}; SUF=; [ "$ARCH" = "$HOST" ] || SUF=-$ARCH
ROOT=$PWD; TP=$ROOT/build/third_party$SUF; J=${JOBS:-2}
export PATH=$ROOT/tools/venv/bin:$ROOT/tools/nasm/bin:$PATH MACOSX_DEPLOYMENT_TARGET=14.4   # Qt 6.12's minimum
mkdir -p "$TP" logs
CROSS=()   # Meson takes the other processor from a file, CMake from CMAKE_OSX_ARCHITECTURES
if [ -n "$SUF" ]; then
  fam=$ARCH; [ "$ARCH" = arm64 ] && fam=aarch64
  { echo "[binaries]"; for t in c:clang cpp:clang++ objc:clang ar:ar ranlib:ranlib strip:strip nm:nm; do echo "${t%:*} = '${t#*:}'"; done
    echo "[built-in options]"; for o in c_args cpp_args objc_args c_link_args cpp_link_args objc_link_args; do echo "$o = ['-arch', '$ARCH']"; done
    printf "[host_machine]\nsystem = 'darwin'\nsubsystem = 'macos'\ncpu_family = '%s'\ncpu = '%s'\nendian = 'little'\n" "$fam" "$fam"; } >"$TP/cross.ini"
  CROSS=(--cross-file "$TP/cross.ini")
fi
cm() {   # name, source, install prefix, options
  local n=$1 s=$2 p=$3; shift 3
  cmake -S "$s" -B "$TP/$n-build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="$ARCH" -DCMAKE_INSTALL_PREFIX="$p" -DCMAKE_INSTALL_LIBDIR=lib -DBUILD_SHARED_LIBS=OFF -DCMAKE_IGNORE_PREFIX_PATH="/usr/local;/opt/homebrew;/opt/local" "$@"
  cmake --build "$TP/$n-build" -j "$J"; cmake --install "$TP/$n-build"
}
# mbedTLS locks with pthreads; mbedTLS, curl and the core must all be compiled with these two defines.
# Its messages name source files: without the folder of this computer.
MB="-DMBEDTLS_THREADING_C -DMBEDTLS_THREADING_PTHREAD -ffile-prefix-map=$ROOT/="
do_net() {
  local D=$TP/curldeps
  cm mbedtls third_party/mbedtls-4.3.0 "$TP/mbedtls" -DCMAKE_C_FLAGS="$MB" -DENABLE_PROGRAMS=OFF -DENABLE_TESTING=OFF -DUSE_STATIC_MBEDTLS_LIBRARY=ON -DUSE_SHARED_MBEDTLS_LIBRARY=OFF -DMBEDTLS_FATAL_WARNINGS=OFF
  cm brotli third_party/brotli-1.2.1 "$D" -DBROTLI_DISABLE_TESTS=ON -DBROTLI_BUILD_TOOLS=OFF
  cm nghttp2 third_party/nghttp2-1.71.0 "$D" -DENABLE_LIB_ONLY=ON -DBUILD_STATIC_LIBS=ON -DENABLE_DOC=OFF -DBUILD_TESTING=OFF
  cm curl third_party/curl-8.24.0 "$TP/curl" -DCMAKE_C_FLAGS="$MB -DNGHTTP2_STATICLIB" -DCMAKE_PREFIX_PATH="$TP/mbedtls;$D" \
    -DBUILD_STATIC_LIBS=ON -DBUILD_CURL_EXE=OFF -DBUILD_TESTING=OFF -DBUILD_EXAMPLES=OFF -DBUILD_LIBCURL_DOCS=OFF -DBUILD_MISC_DOCS=OFF -DENABLE_CURL_MANUAL=OFF \
    -DCURL_USE_MBEDTLS=ON -DCURL_USE_OPENSSL=OFF -DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF -DUSE_LIBIDN2=OFF -DUSE_APPLE_IDN=OFF -DCURL_ZSTD=OFF \
    -DCURL_CA_BUNDLE=none -DCURL_CA_PATH=none \
    -DUSE_NGHTTP2=ON -DCURL_ZLIB=ON -DCURL_BROTLI=ON -DHTTP_ONLY=ON -DCURL_DISABLE_LDAP=ON -DCURL_DISABLE_NTLM=ON \
    -DCURL_DISABLE_KERBEROS_AUTH=ON -DCURL_DISABLE_NEGOTIATE_AUTH=ON -DCURL_DISABLE_AWS=ON
}
do_quickjs() {
  cmake -S engines/quickjs-ng -B "build/quickjs-ng/mac$SUF" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_OSX_ARCHITECTURES="$ARCH" -DBUILD_SHARED_LIBS=OFF -DQJS_BUILD_LIBC=OFF -DQJS_BUILD_EXAMPLES=OFF
  cmake --build "build/quickjs-ng/mac$SUF" --target qjs -j "$J"
}
setup() { local b=$1; shift; if [ -f "$b/build.ninja" ]; then meson setup --reconfigure "$b" "$@"; else meson setup "$b" "$@" "${CROSS[@]+"${CROSS[@]}"}"; fi; }
# MP3 downloads (core/src/bt_download.cpp): macOS has no encoder of its own.
do_lame() {
  local host=$ARCH; [ "$ARCH" = arm64 ] && host=aarch64
  mkdir -p "$TP/lame-build"; cd "$TP/lame-build"
  [ -f Makefile ] || CC=clang CFLAGS="-O2 -arch $ARCH -ffile-prefix-map=$ROOT/=" LDFLAGS="-arch $ARCH" "$ROOT/third_party/lame-3.100/configure" --host="$host-apple-darwin" --prefix="$TP/lame" \
    --disable-shared --enable-static --disable-frontend --disable-decoder --disable-gtktest --disable-dependency-tracking
  make -j "$J"; make install; cd "$ROOT"
}
# The small FFmpeg of downloads (core/src/bt_download.cpp: joining, MP3 through LAME) and
# of the native player (app/native-mac: reading the files, sound, and VP9 and H.264 where the hardware does not decode them).
do_ffmpeg() {   # after LAME
  python3 -I patches/ffmpeg/mov-seek-last-fragment.py third_party/ffmpeg   # seeking near the end of a video, twice
  local asm=(); [ "$ARCH" = x86_64 ] && asm=(-Dx86asm=enabled)
  setup "$TP/ffmpeg-dl" third_party/ffmpeg --buildtype=release --auto-features=disabled -Ddefault_library=static -Dprograms=disabled -Dtests=disabled -Dpthreads=enabled \
    -Davcodec=enabled -Davformat=enabled -Dswresample=enabled -Davdevice=disabled -Davfilter=disabled -Dswscale=disabled -Dfile_protocol=enabled \
    -Dmov_demuxer=enabled -Dmatroska_demuxer=enabled -Dmov_muxer=enabled -Dmp4_muxer=enabled -Dipod_muxer=enabled -Drtp_muxer=enabled -Dac3_parser=enabled \
    -Dpgs_frame_merge_bsf=enabled -Dmatroska_muxer=enabled -Dmp3_muxer=enabled -Dogg_muxer=enabled -Dopus_muxer=enabled \
    -Daac_decoder=enabled -Dopus_decoder=enabled -Daac_adtstoasc_bsf=enabled -Dvp9_superframe_bsf=enabled \
    -Dvp9_decoder=enabled -Dvp9_parser=enabled -Dh264_decoder=enabled -Dvp9_superframe_split_bsf=enabled \
    -Dmpegts_demuxer=enabled -Dh264_parser=enabled -Daac_parser=enabled -Dextract_extradata_bsf=enabled \
    -Dlibmp3lame=enabled -Dlibmp3lame_encoder=enabled -Dc_args="-arch $ARCH -I$TP/lame/include" -Dc_link_args="-arch $ARCH -L$TP/lame/lib" "${asm[@]+"${asm[@]}"}"
  ninja -C "$TP/ffmpeg-dl" -j "$J"
}
do_media() { do_lame; do_ffmpeg; }
# AV1 where the hardware does not decode it (app/native-mac).
do_dav1d() {
  setup "$TP/dav1d" third_party/dav1d-1.5.5 --buildtype=release -Ddefault_library=static -Denable_tools=false -Denable_tests=false -Denable_examples=false -Denable_asm=true
  ninja -C "$TP/dav1d" -j "$J"
}
[ $# -gt 0 ] || set -- net quickjs media dav1d
pids=(); names=()
for p in "$@"; do ( set -e; "do_$p" ) >"logs/deps-$p$SUF.log" 2>&1 & pids+=($!); names+=("$p"); done
bad=0
for i in "${!pids[@]}"; do if wait "${pids[$i]}"; then echo "${names[$i]}: built"; else echo "${names[$i]}: FAILED (logs/deps-${names[$i]}$SUF.log)"; tail -15 "logs/deps-${names[$i]}$SUF.log"; bad=1; fi; done
exit $bad
