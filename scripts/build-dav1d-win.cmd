@echo off
rem Usage: vsenv.cmd x64 scripts\build-dav1d-win.cmd
rem dav1d (AV1 in software, BSD) for our own player (app/native-win), static, into build\third_party\dav1d-x64.
rem The source: third_party\_dl\dav1d-1.5.5.tar.xz, unpacked beside FFmpeg's.
if not exist third_party\mpv-0.42.0\subprojects\dav1d-1.5.5 tar -xf third_party\_dl\dav1d-1.5.5.tar.xz -C third_party\mpv-0.42.0\subprojects || exit /b 1
set PATH=C:\proj\BoxTube\tools\nasm\nasm-3.02;%PATH%
set MESON=python -I -m mesonbuild.mesonmain
set B=build\third_party\dav1d-x64
if not exist %B%\build.ninja %MESON% setup %B% third_party\mpv-0.42.0\subprojects\dav1d-1.5.5 --native-file scripts\mpv-clang-cl.ini --buildtype=release -Ddefault_library=static -Denable_tools=false -Denable_tests=false -Denable_examples=false -Denable_asm=true || exit /b 1
ninja -C %B% || exit /b 1
