@echo off
rem Reproducible JavaScriptCore (JSCOnly port) build for Windows with clang-cl.
rem Usage: build-jsc-win.cmd <variant> [configure|build|all] [ninja targets...]
rem   variants:
rem     x64-jit     x86-64, default tiers (LLInt asm + Baseline + DFG + FTL, WebAssembly)
rem     x64-nojit   x86-64, ENABLE_JIT=OFF (asm LLInt only)
rem     x64-cloop   x86-64, ENABLE_C_LOOP=ON (portable C++ interpreter, no asm)
rem     x86-cloop   i686,   ENABLE_C_LOOP=ON (needs patches\jsc\*.diff applied, see report\notes-jsc.md)
rem     x64-jit-mi        as x64-jit but mimalloc instead of libpas (no ~275 MB commit reservation)
rem     x64-jit-slim      mimalloc, static ICU with minimal data (tools\icu-static\x64, see patches\jsc\icu-static),
rem                       no FTL/WebAssembly/sampling profiler, no /Zi, /OPT:REF + /OPT:SAFEICF (BOXTUBE_SLIM=ON, patch 0003)
rem     x64-jit-baseline  as x64-jit-slim but DFG off too (LLInt + Baseline JIT only)
rem Output: C:\proj\BoxTube\build\jsc\<variant>\bin\jsc.exe
rem Requires: tools\ruby (RubyInstaller 4.0.10), tools\icu\{x64,x86} (ICU4C 79.1 official binaries),
rem           tools\python, VS 18 BuildTools with clang-cl, Git-for-Windows perl.
setlocal EnableDelayedExpansion
set ROOT=C:\proj\BoxTube
set VARIANT=%1
set STEP=%2
if "%VARIANT%"=="" (echo usage: %0 ^<x64-jit^|x64-nojit^|x64-cloop^|x86-cloop^> [configure^|build^|all] & exit /b 2)
if "%STEP%"=="" set STEP=all
set TARGETS=%3 %4 %5 %6
if "%3"=="" set TARGETS=jsc
if "%JOBS%"=="" set JOBS=12

set ARCH=x64
set VCARCH=x64
set ICU=%ROOT%\tools\icu\x64
set ICUBIN=%ROOT%\tools\icu\x64\bin64
set M32=
set EXTRA=
if "%VARIANT%"=="x64-jit"   set EXTRA=
if "%VARIANT%"=="x64-nojit" set EXTRA=-DENABLE_JIT=OFF -DENABLE_DFG_JIT=OFF -DENABLE_FTL_JIT=OFF -DENABLE_WEBASSEMBLY=OFF -DENABLE_WEBASSEMBLY_BBQJIT=OFF -DENABLE_WEBASSEMBLY_OMGJIT=OFF -DENABLE_SAMPLING_PROFILER=OFF
if "%VARIANT%"=="x64-cloop" set EXTRA=-DENABLE_C_LOOP=ON -DENABLE_JIT=OFF -DENABLE_DFG_JIT=OFF -DENABLE_FTL_JIT=OFF -DENABLE_WEBASSEMBLY=OFF -DENABLE_WEBASSEMBLY_BBQJIT=OFF -DENABLE_WEBASSEMBLY_OMGJIT=OFF -DENABLE_SAMPLING_PROFILER=OFF
if "%VARIANT%"=="x86-cloop" (
    rem 32-bit defaults to USE_SYSTEM_MALLOC=ON which bmalloc/BPlatform.h rejects on Windows with an #error, so use mimalloc
    set EXTRA=-DENABLE_C_LOOP=ON -DENABLE_JIT=OFF -DENABLE_DFG_JIT=OFF -DENABLE_FTL_JIT=OFF -DENABLE_WEBASSEMBLY=OFF -DENABLE_WEBASSEMBLY_BBQJIT=OFF -DENABLE_WEBASSEMBLY_OMGJIT=OFF -DENABLE_SAMPLING_PROFILER=OFF -DUSE_SYSTEM_MALLOC=OFF -DUSE_MIMALLOC=ON
    set ARCH=x86
    set VCARCH=x64_x86
    set ICU=%ROOT%\tools\icu\x86
    set ICUBIN=%ROOT%\tools\icu\x86\bin
    set M32=-m32
)
set MI=-DUSE_SYSTEM_MALLOC=OFF -DUSE_MIMALLOC=ON
set SLIM=%MI% -DBOXTUBE_SLIM=ON -DENABLE_FTL_JIT=OFF -DENABLE_WEBASSEMBLY=OFF -DENABLE_WEBASSEMBLY_BBQJIT=OFF -DENABLE_WEBASSEMBLY_OMGJIT=OFF -DENABLE_SAMPLING_PROFILER=OFF -DENABLE_REMOTE_INSPECTOR=OFF
set ICUSTATIC=0
if "%VARIANT%"=="x64-jit-mi" set EXTRA=%MI%
if "%VARIANT%"=="x64-jit-slim" set EXTRA=%SLIM%
if "%VARIANT%"=="x64-jit-baseline" set EXTRA=%SLIM% -DENABLE_DFG_JIT=OFF
if "%VARIANT%"=="x64-jit-slim" set ICUSTATIC=1
if "%VARIANT%"=="x64-jit-baseline" set ICUSTATIC=1
if "%ICUSTATIC%"=="1" set ICU=%ROOT%\tools\icu-static\x64
if "%ICUSTATIC%"=="1" set M32=-DU_STATIC_IMPLEMENTATION
if not "%JSC_EXTRA_CMAKE%"=="" set EXTRA=%EXTRA% %JSC_EXTRA_CMAKE%

call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" %VCARCH% >nul 2>nul
set PATH=%ROOT%\tools\ruby\bin;%ROOT%\tools\python;%ROOT%\tools\node;%PATH%

set SRC=%ROOT%\engines\webkit
set OUT=%ROOT%\build\jsc\%VARIANT%
if not exist "%OUT%" mkdir "%OUT%"

if "%STEP%"=="build" goto build

cmake -S "%SRC%" -B "%OUT%" -G Ninja ^
  -DPORT=JSCOnly -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl ^
  "-DCMAKE_C_FLAGS=%M32%" "-DCMAKE_CXX_FLAGS=%M32%" ^
  -DENABLE_STATIC_JSC=ON -DDEVELOPER_MODE=OFF -DENABLE_API_TESTS=OFF ^
  -DUSE_SYSTEM_UNIFDEF=OFF ^
  "-DICU_ROOT=%ICU%" ^
  "-DPERL_EXECUTABLE=C:/Program Files/Git/usr/bin/perl.exe" ^
  "-DRuby_EXECUTABLE=%ROOT:\=/%/tools/ruby/bin/ruby.exe" ^
  "-DPython_EXECUTABLE=%ROOT:\=/%/tools/python/python.exe" ^
  %EXTRA%
if errorlevel 1 exit /b 1
if "%STEP%"=="configure" exit /b 0

:build
cmake --build "%OUT%" -j %JOBS% --target %TARGETS% -- %NINJA_ARGS%
if errorlevel 1 exit /b 1
rem jsc.exe needs the ICU DLLs next to it (not for the static-ICU variants)
if "%ICUSTATIC%"=="1" exit /b 0
if exist "%OUT%\bin\jsc.exe" copy /y "%ICUBIN%\icuuc79.dll" "%OUT%\bin\" >nul & copy /y "%ICUBIN%\icuin79.dll" "%OUT%\bin\" >nul & copy /y "%ICUBIN%\icudt79.dll" "%OUT%\bin\" >nul
exit /b 0
