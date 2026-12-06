@echo off
rem Reproducible Escargot build for Windows (MSVC + Ninja).
rem Usage: build-escargot-win.cmd [x86|x64] [variant] [extra cmake -D args...]
rem   variant: noicu (default)  - no ICU/Intl/Temporal, threading ON, code cache OFF
rem            noicu-nothread   - as noicu but ESCARGOT_THREADING=OFF (no SharedArrayBuffer/Atomics)
rem            codecache        - as noicu but ESCARGOT_CODE_CACHE=ON (upstream is POSIX-only: fails with #error unless patches\escargot\*.diff applied)
rem            munmap           - as noicu but bdwgc built with USE_MUNMAP (returns freed heap to the OS; upstream enables this only on non-Windows)
rem            icu-dlopen       - ICU via runtime binder (LoadLibrary of Windows 10 icu.dll / icuuc.dll+icuin.dll)
rem Output: C:\proj\BoxTube\build\escargot\<arch>[-variant]\{escargot.lib,escargot.exe,third_party\GCutil\gc-lib.lib,...}
rem Self-contained: loads the MSVC environment itself (same as scripts\vsenv.cmd).
setlocal
set ROOT=C:\proj\BoxTube
set SRC=%ROOT%\engines\escargot
set ARCH=%1
if "%ARCH%"=="" set ARCH=x86
set VARIANT=%2
if "%VARIANT%"=="" set VARIANT=noicu
set EXTRA=%3 %4 %5 %6 %7 %8 %9

if "%ARCH%"=="x86" (set VCARCH=x64_x86& set PROC=x86) else (set VCARCH=x64& set PROC=x64)
if not defined VSCMD_VER call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" %VCARCH% >nul
set PATH=%ROOT%\tools\node;%ROOT%\tools\python;%PATH%

set CODECACHE=OFF
if "%VARIANT%"=="noicu" (
  set OUT=%ROOT%\build\escargot\%ARCH%
  set OPTS=-DESCARGOT_LIBICU_SUPPORT=OFF -DESCARGOT_TEMPORAL=OFF -DESCARGOT_THREADING=ON
) else if "%VARIANT%"=="noicu-nothread" (
  set OUT=%ROOT%\build\escargot\%ARCH%-nothread
  set OPTS=-DESCARGOT_LIBICU_SUPPORT=OFF -DESCARGOT_TEMPORAL=OFF -DESCARGOT_THREADING=OFF
) else if "%VARIANT%"=="codecache" (
  set OUT=%ROOT%\build\escargot\%ARCH%-codecache
  set CODECACHE=ON
  set OPTS=-DESCARGOT_LIBICU_SUPPORT=OFF -DESCARGOT_TEMPORAL=OFF -DESCARGOT_THREADING=ON
) else if "%VARIANT%"=="munmap" (
  set OUT=%ROOT%\build\escargot\%ARCH%-munmap
  set OPTS=-DESCARGOT_LIBICU_SUPPORT=OFF -DESCARGOT_TEMPORAL=OFF -DESCARGOT_THREADING=ON -DGCUTIL_CFLAGS_FROM_EXTERNAL=-DUSE_MUNMAP=1;-DMUNMAP_THRESHOLD=1
) else if "%VARIANT%"=="icu-dlopen" (
  set OUT=%ROOT%\build\escargot\%ARCH%-icu
  set OPTS=-DESCARGOT_LIBICU_SUPPORT=ON -DESCARGOT_LIBICU_SUPPORT_VENDORED=OFF -DESCARGOT_LIBICU_SUPPORT_WITH_DLOPEN=ON -DESCARGOT_THREADING=ON
) else (
  echo unknown variant %VARIANT% & exit /b 2
)

cmake -S "%SRC%" -B "%OUT%" -G Ninja ^
  -DCMAKE_SYSTEM_NAME=Windows -DCMAKE_SYSTEM_VERSION:STRING=10.0 -DCMAKE_SYSTEM_PROCESSOR=%PROC% ^
  -DCMAKE_C_COMPILER=cl -DCMAKE_CXX_COMPILER=cl -DCMAKE_BUILD_TYPE=Release ^
  -DESCARGOT_ENABLE_SHELL=ON -DESCARGOT_BUILD_SHARED_LIBS=OFF ^
  -DESCARGOT_WASM=OFF -DESCARGOT_CODE_CACHE=%CODECACHE% -DESCARGOT_DEBUGGER=OFF ^
  -DESCARGOT_TCO=ON -DESCARGOT_SHADOWREALM=OFF -DESCARGOT_TEST=OFF -DESCARGOT_NAPI=OFF ^
  %OPTS% %EXTRA%
if errorlevel 1 exit /b 1
cmake --build "%OUT%"
if errorlevel 1 exit /b 1
echo BUILD OK: %OUT%
dir "%OUT%\escargot.exe" "%OUT%\escargot.lib" | findstr escargot
endlocal
