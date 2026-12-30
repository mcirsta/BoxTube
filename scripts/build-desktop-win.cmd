@echo off
rem Usage: vsenv.cmd x64 scripts\build-desktop-win.cmd   Builds app\desktop into build\desktop-x64 (boxtube.exe with Qt next to it).
rem Needs the core's libraries (build-core-win.cmd), build-ffmpeg-dl-win.cmd, build-dav1d-win.cmd and build-webp-win.cmd (thumbnails
rem are WebP) to have run first.
set QTDIR=C:\Qt\6.12.1\msvc2022_64
set OUT=build\desktop-x64
cmake -S app\desktop -B %OUT% -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_PREFIX_PATH=%QTDIR% || exit /b 1
cmake --build %OUT% || exit /b 1
%QTDIR%\bin\windeployqt.exe --release --no-translations --no-system-d3d-compiler --no-opengl-sw --qmldir app\desktop\qml %OUT%\boxtube.exe >nul || exit /b 1
copy /y build\third_party\qtimageformats-x64\plugins\imageformats\qwebp.dll %OUT%\imageformats\ >nul || exit /b 1
