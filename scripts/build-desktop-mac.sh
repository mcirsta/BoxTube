#!/bin/bash
# Builds BoxTube.app into dist/macos (Qt and the core's scripts inside; signed ad hoc).
# Run scripts/fetch-deps-mac.sh and scripts/build-deps-mac.sh first.   JOBS=<n>: compilers at once (default 4).   OUT=<folder>: elsewhere than dist/macos.
# ARCH=arm64 or x86_64: for the other kind of Mac, into dist/macos-<arch> (build-deps-mac.sh with the same ARCH first).
set -euo pipefail
cd "$(dirname "$0")/.."
HOST=$(uname -m); ARCH=${ARCH:-$HOST}; SUF=; [ "$ARCH" = "$HOST" ] || SUF=-$ARCH
ROOT=$PWD; QT=${QTDIR:-$ROOT/tools/Qt/6.12.1/macos}; B=$ROOT/build/desktop-mac$SUF; APP=${OUT:-$ROOT/dist/macos$SUF}/BoxTube.app
export PATH=$ROOT/tools/venv/bin:$PATH
ICONS=$B/boxtube.iconset; mkdir -p "$ICONS"
for s in 16 32 128 256 512; do cp app/icons/png/boxtube-$s.png "$ICONS/icon_${s}x${s}.png"; done
cp app/icons/png/boxtube-32.png "$ICONS/icon_16x16@2x.png"; cp app/icons/png/boxtube-64.png "$ICONS/icon_32x32@2x.png"
cp app/icons/png/boxtube-256.png "$ICONS/icon_128x128@2x.png"; cp app/icons/png/boxtube-512.png "$ICONS/icon_256x256@2x.png"
iconutil -c icns "$ICONS" -o "$B/boxtube.icns"
cmake -S app/desktop -B "$B" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_PREFIX_PATH="$QT" -DCMAKE_OSX_ARCHITECTURES="$ARCH" -DBT_MAC_SUFFIX="$SUF" >"$B/configure.log" || { cat "$B/configure.log"; exit 1; }
cmake --build "$B" -j "${JOBS:-4}"
rm -rf "$APP"; mkdir -p "$(dirname "$APP")"; cp -R "$B/BoxTube.app" "$APP"
RES=$APP/Contents/Resources
printf "[Paths]\nPlugins = PlugIns\nQmlImports = Resources/qml\n" >"$RES/qt.conf"   # in place of the build folder's, which names folders of this computer
for f in core/js/{session,web,tv,account,pot}.js harness/js/{shim,driver,dom-data,dom-ifaces,dom}.js core/certs/cacert.pem LICENSE; do mkdir -p "$RES/$(dirname "$f")"; cp "$f" "$RES/$f"; done
cp "$B/boxtube.icns" "$RES/"
"$QT/bin/macdeployqt" "$APP" -qmldir=app/desktop/qml -verbose=1 -no-strip   # the functions keep their names, for the stack of a crash
rm -rf "$APP/Contents/PlugIns/sqldrivers"   # databases, not used; three of them want libraries that are not there
codesign --force --deep --sign - "$APP"
codesign --verify --deep --strict "$APP"
echo "built $APP"
