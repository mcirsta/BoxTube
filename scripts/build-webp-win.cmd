@echo off
rem Usage: vsenv.cmd x64 scripts\build-webp-win.cmd   Builds Qt's WebP image plugin (qwebp.dll, bundled libwebp) from
rem qtimageformats-everywhere-src-6.12.1 for the installed Qt; build-desktop-win.cmd copies it next to the app.
set QTDIR=C:\Qt\6.12.1\msvc2022_64
set SRC=build\third_party\dl-qtimageformats\qtimageformats-everywhere-src-6.12.1
set B=build\third_party\qtimageformats-x64
cmake -S %SRC% -B %B% -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_PREFIX_PATH=%QTDIR% -DFEATURE_system_webp=OFF -DFEATURE_tiff=OFF -DFEATURE_mng=OFF -DFEATURE_jasper=OFF || exit /b 1
cmake --build %B% --target QWebpPlugin || exit /b 1
