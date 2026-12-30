#!/bin/bash
# Packs BoxTube.app into a disk image for one kind of Mac, with a .sha256 beside it: dist/macos-packages/BoxTube-<version>-macos-<kind>.dmg
# Usage: [ARCH=arm64|x86_64] [LABEL=alpha.1] scripts/package-mac.sh    Build first: build-deps-mac.sh and build-desktop-mac.sh with the same ARCH.
# FROM=<folder>: the app from there (build-desktop-mac.sh's OUT).   LABEL is added to the version in the file name. Signed ad hoc (no Apple developer certificate): macOS asks before the first start.
set -euo pipefail
cd "$(dirname "$0")/.."
HOST=$(uname -m); ARCH=${ARCH:-$HOST}; SUF=; [ "$ARCH" = "$HOST" ] || SUF=-$ARCH
ROOT=$PWD; SRC=${FROM:-$ROOT/dist/macos$SUF}/BoxTube.app; OUT=$ROOT/dist/macos-packages; STAGE=$ROOT/build/package-mac-$ARCH
case $ARCH in arm64) KIND=apple-silicon;; x86_64) KIND=intel;; *) echo "unknown ARCH: $ARCH" >&2; exit 1;; esac
[ -d "$SRC" ] || { echo "$SRC does not exist: build it first" >&2; exit 1; }
VERSION=$(plutil -extract CFBundleShortVersionString raw "$SRC/Contents/Info.plist")${LABEL:+-$LABEL}
rm -rf "$STAGE"; mkdir -p "$STAGE" "$OUT"
ditto "$SRC" "$STAGE/BoxTube.app"
APP=$STAGE/BoxTube.app

# Qt comes for both kinds of Mac in one file: keep the half this package is for.
while IFS= read -r -d '' f; do
  archs=$(lipo -archs "$f" 2>/dev/null) || continue
  case " $archs " in *" $ARCH "*) ;; *) echo "not for $ARCH: $f" >&2; exit 1;; esac
  [ "$archs" = "$ARCH" ] || { lipo "$f" -thin "$ARCH" -output "$f.thin"; chmod "$(stat -f %Lp "$f")" "$f.thin"; mv "$f.thin" "$f"; }
done < <(find "$APP" -type f \( -perm -u+x -o -name '*.dylib' \) -print0)

# The license of BoxTube and of every library that ships in it.
L=$APP/Contents/Resources/licenses; mkdir -p "$L"
lic() { cp "$2" "$L/$1"; }
lic BoxTube-GPL-3.0.txt LICENSE
lic Qt-LGPL-3.0.txt third_party/ffmpeg/COPYING.LGPLv3
lic Qt-GPL-3.0.txt third_party/ffmpeg/COPYING.GPLv3
lic libwebp.txt third_party/_dl/libwebp-COPYING
lic FFmpeg.md third_party/ffmpeg/LICENSE.md
lic FFmpeg-LGPL-2.1.txt third_party/ffmpeg/COPYING.LGPLv2.1
lic dav1d.txt third_party/dav1d-1.5.5/COPYING
lic LAME.txt third_party/lame-3.100/COPYING
lic curl.txt third_party/curl-8.24.0/COPYING
lic Mbed-TLS.txt third_party/mbedtls-4.3.0/LICENSE
lic nghttp2.txt third_party/nghttp2-1.71.0/COPYING
lic Brotli.txt third_party/brotli-1.2.1/LICENSE
lic QuickJS-NG.txt engines/quickjs-ng/LICENSE

codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"
if grep -rlF "$HOME" "$APP"; then echo "the files above name this computer's folders" >&2; exit 1; fi

ln -s /Applications "$STAGE/Applications"
NAME=BoxTube-$VERSION-macos-$KIND.dmg
rm -f "$OUT/$NAME" "$OUT/$NAME.sha256"
hdiutil create -quiet -volname "BoxTube $VERSION" -srcfolder "$STAGE" -fs HFS+ -format ULFO "$OUT/$NAME"
(cd "$OUT" && shasum -a 256 "$NAME" >"$NAME.sha256")   # the format shasum -a 256 -c reads
echo "packaged $OUT/$NAME ($(du -h "$OUT/$NAME" | cut -f1 | tr -d ' '))"
