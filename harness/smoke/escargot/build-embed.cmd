@echo off
rem Usage: build-embed.cmd <x86|x64> [builddir-suffix]   (run via scripts\vsenv.cmd <arch> or standalone)
setlocal
set ROOT=C:\proj\BoxTube
set ARCH=%1
if "%ARCH%"=="" set ARCH=x86
set B=%ROOT%\build\escargot\%ARCH%%2
if "%ARCH%"=="x86" (set VCARCH=x64_x86) else (set VCARCH=x64)
if not defined VSCMD_VER call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" %VCARCH% >nul
set LIBS=
for /r "%B%" %%f in (*.lib) do call set LIBS=%%LIBS%% "%%f"
cl /nologo /std:c++17 /O2 /EHsc /MD /I"%ROOT%\engines\escargot\src\api" "%ROOT%\harness\smoke\escargot\embed.cpp" /Fo"%B%\embed.obj" /Fe"%B%\embed.exe" /link %LIBS% psapi.lib user32.lib
endlocal
