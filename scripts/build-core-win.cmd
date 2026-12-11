@echo off
rem Usage: vsenv.cmd x64 scripts\build-core-win.cmd   Builds core\ into build\core-x64 (boxtube_core.lib, btcli.exe).
cmake -S core -B build\core-x64 -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang-cl || exit /b 1
cmake --build build\core-x64 || exit /b 1
