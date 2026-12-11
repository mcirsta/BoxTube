@echo off
rem Usage: vsenv.cmd x64 scripts\build-desktop-win.cmd   Builds app\desktop into build\desktop-x64 (boxtube.exe with Qt and mpv next to it).
set QTDIR=C:\Qt\6.12.1\msvc2022_64
cmake -S app\desktop -B build\desktop-x64 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_PREFIX_PATH=%QTDIR% || exit /b 1
cmake --build build\desktop-x64 || exit /b 1
copy /y build\third_party\mpv-x64-build\mpv-2.dll build\desktop-x64\ >nul || exit /b 1
%QTDIR%\bin\windeployqt.exe --release --no-translations --no-system-d3d-compiler --no-opengl-sw --qmldir app\desktop\qml build\desktop-x64\boxtube.exe >nul || exit /b 1
