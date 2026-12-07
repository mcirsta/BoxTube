@echo off
rem AOT-compile a JS file to a native i686 exe with shermes on Windows.
rem shermes' own driver passes gcc-style flags to cl.exe and fails (D8021), and MSVC C cannot
rem compile the generated C (C2099/C2133), so: shermes -emit-c, then clang (not clang-cl) -m32.
rem Usage: scripts\vsenv.cmd x86 harness\smoke\hermes\shermes-aot-win.cmd in.js out.exe
set B=C:\proj\BoxTube\build\hermes\x86
"%B%\bin\shermes.exe" -emit-c -O -o "%~2.c" "%~1" || exit /b 1
clang -m32 -O2 -I"%B%\lib\config" -IC:\proj\BoxTube\engines\hermes\include -DNDEBUG -fno-strict-aliasing -fno-strict-overflow "%~2.c" -L"%B%\lib" -L"%B%\tools\shermes" -lshermes_console -lhermesvm -o "%~2" || exit /b 1
echo Run with %B%\lib and %B%\tools\shermes on PATH (hermesvm.dll, shermes_console.dll).
