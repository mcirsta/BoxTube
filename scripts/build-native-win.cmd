@echo off
rem Usage: vsenv.cmd x64 scripts\build-native-win.cmd   Builds app\native-win, our own player with its test window, into build\native-win-x64.
rem Needs build-ffmpeg-dl-win.cmd and build-dav1d-win.cmd to have run first. To run it: C:\Qt\6.12.1\msvc2022_64\bin in PATH.
cmake -S app\native-win -B build\native-win-x64 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_PREFIX_PATH=C:\Qt\6.12.1\msvc2022_64 || exit /b 1
cmake --build build\native-win-x64
