@echo off
rem Usage: vsenv.cmd x64 scripts\build-desktop-win.cmd   Builds app\desktop into build\desktop-x64 (boxtube.exe with Qt and mpv next to it).
rem With "native" after it: with our own player instead of mpv (app\native-win), into build\desktop-native-x64.
rem Needs build-mpv-win.cmd and build-webp-win.cmd (thumbnails are WebP) to have run first.
set QTDIR=C:\Qt\6.12.1\msvc2022_64
set OUT=build\desktop-x64
set NATIVE=OFF
if "%1"=="native" set OUT=build\desktop-native-x64
if "%1"=="native" set NATIVE=ON
cmake -S app\desktop -B %OUT% -DBOXTUBE_NATIVE_PLAYER=%NATIVE% -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_PREFIX_PATH=%QTDIR% || exit /b 1
cmake --build %OUT% || exit /b 1
if %NATIVE%==OFF copy /y build\third_party\mpv-x64-build\mpv-2.dll %OUT%\ >nul || exit /b 1
%QTDIR%\bin\windeployqt.exe --release --no-translations --no-system-d3d-compiler --no-opengl-sw --qmldir app\desktop\qml %OUT%\boxtube.exe >nul || exit /b 1
copy /y build\third_party\qtimageformats-x64\plugins\imageformats\qwebp.dll %OUT%\imageformats\ >nul || exit /b 1
