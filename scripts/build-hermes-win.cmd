@echo off
rem Reproducible Hermes V1 (static_h) build for Windows.
rem Usage (from any directory; loads the MSVC environment itself):
rem   scripts\build-hermes-win.cmd <x86|x64> [msvc|clangcl] [targets...]
rem Output: C:\proj\BoxTube\build\hermes\<arch>[-clangcl]
rem Source: C:\proj\BoxTube\engines\hermes  (branch static_h, see report\notes-hermes.md for commit)
rem Env overrides: HERMES_JOBS (default 12), HERMES_EXTRA_CMAKE (extra -D flags)
setlocal
set ROOT=C:\proj\BoxTube
set ARCH=%1
if "%ARCH%"=="" set ARCH=x86
set TOOLCHAIN=%2
if "%TOOLCHAIN%"=="" set TOOLCHAIN=msvc
set TARGETS=%3 %4 %5 %6 %7 %8 %9
if "%3"=="" set TARGETS=hermesvm hermesvm_a hermesvmlean hermesvmlean_a jsi hermes hermesc shermes
if "%HERMES_JOBS%"=="" set HERMES_JOBS=12

if "%ARCH%"=="x86" (set VCARCH=x64_x86) else (set VCARCH=x64)
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" %VCARCH% >nul
set PATH=%ROOT%\tools\node;%ROOT%\tools\python;%PATH%

set SRC=%ROOT%\engines\hermes
if not exist "%SRC%\CMakeLists.txt" (
  git clone --depth 1 --branch static_h https://github.com/facebook/hermes "%SRC%" || exit /b 1
)

set BUILD=%ROOT%\build\hermes\%ARCH%
set COMPILER_FLAGS=
if "%TOOLCHAIN%"=="clangcl" (
  set BUILD=%ROOT%\build\hermes\%ARCH%-clangcl
  if "%ARCH%"=="x86" (
    set COMPILER_FLAGS=-DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_C_FLAGS=-m32 -DCMAKE_CXX_FLAGS=-m32 -DCMAKE_ASM_FLAGS=-m32 -DCMAKE_LINKER=link.exe
  ) else (
    set COMPILER_FLAGS=-DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_LINKER=link.exe
  )
) else (
  set COMPILER_FLAGS=-DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl
)

rem 32-bit: HEAP_HV_PREFER32 => 32-bit heap values + boxed doubles (HERMESVM_BOXED_DOUBLES).
rem 64-bit: HEAP_HV_PREFER32 => compressed pointers + boxed doubles + contiguous heap (Hades).
rem HERMESVM_EXCEPTION_ON_OOM=ON: heap exhaustion throws a C++ exception (JSOutOfMemoryError) instead of hermes_fatal.
rem Intl stays OFF (no Windows backend that we want; see notes).
cmake -S "%SRC%" -B "%BUILD%" -G Ninja ^
  -DCMAKE_BUILD_TYPE=Release ^
  %COMPILER_FLAGS% ^
  -DHERMESVM_HEAP_HV_MODE=HEAP_HV_PREFER32 ^
  -DHERMESVM_EXCEPTION_ON_OOM=ON ^
  -DHERMES_ENABLE_INTL=OFF ^
  -DHERMES_ENABLE_DEBUGGER=OFF ^
  -DHERMES_ENABLE_TEST_SUITE=OFF ^
  -DHERMES_BUILD_LEAN_LIBHERMES=OFF ^
  %HERMES_EXTRA_CMAKE% || exit /b 1

cmake --build "%BUILD%" -j %HERMES_JOBS% --target %TARGETS% || exit /b 1
echo BUILD OK: %BUILD%
