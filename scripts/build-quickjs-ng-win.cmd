@echo off
rem Reproducible QuickJS-NG build for Windows (static lib qjs.lib + qjs.exe shell + embed test).
rem Usage: build-quickjs-ng-win.cmd [x86|x64] [clang|msvc] [clean]
rem   defaults: x86 clang
rem Output:  C:\proj\BoxTube\build\quickjs-ng\<arch>-<compiler>\  (qjs.lib, qjs.exe, qjsc.exe, embed_test.exe, bigscript.exe)
rem Source:  C:\proj\BoxTube\engines\quickjs-ng  (cloned at tag QJS_TAG if missing)
setlocal EnableDelayedExpansion

set ROOT=C:\proj\BoxTube
set QJS_TAG=v0.18.0
set QJS_COMMIT=d7215b0ad3fc2c562e8317fd9bca058fd4863804
set SRC=%ROOT%\engines\quickjs-ng
set HARNESS=%ROOT%\harness\smoke\quickjs-ng

set ARCH=%1
if "%ARCH%"=="" set ARCH=x86
set COMP=%2
if "%COMP%"=="" set COMP=clang
set OUT=%ROOT%\build\quickjs-ng\%ARCH%-%COMP%

if "%ARCH%"=="x86" (set VCARCH=x64_x86) else (set VCARCH=x64)
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" %VCARCH% >nul 2>nul
if errorlevel 1 (echo vcvarsall failed & exit /b 1)
set PATH=%ROOT%\tools\node;%ROOT%\tools\python;%PATH%
rem clang-cl ships with the VS Build Tools (x64-hosted, cross-targets i686 with -m32)
if exist "%VCINSTALLDIR%Tools\Llvm\x64\bin\clang-cl.exe" set PATH=%VCINSTALLDIR%Tools\Llvm\x64\bin;%PATH%

if not exist "%SRC%\quickjs.c" (
    git clone --branch %QJS_TAG% https://github.com/quickjs-ng/quickjs "%SRC%" || exit /b 1
)
for /f %%i in ('git -C "%SRC%" rev-parse HEAD') do set HEAD=%%i
echo Source commit: %HEAD% (expected %QJS_COMMIT%, tag %QJS_TAG%)

if "%3"=="clean" if exist "%OUT%" rmdir /s /q "%OUT%"

if "%COMP%"=="clang" (
    set CC=clang-cl
    if "%ARCH%"=="x86" (set MFLAG=-m32) else (set MFLAG=-m64)
) else (
    set CC=cl
    set MFLAG=
)

rem Release => CMake default "/O2 /Ob2 /DNDEBUG" (+ /MD dynamic UCRT). No extra project options:
rem static library (BUILD_SHARED_LIBS=OFF), libc (std/os modules) kept out of qjs.lib (QJS_BUILD_LIBC=OFF).
cmake -S "%SRC%" -B "%OUT%" -G Ninja ^
  -DCMAKE_BUILD_TYPE=Release ^
  -DCMAKE_C_COMPILER=%CC% ^
  "-DCMAKE_C_FLAGS=%MFLAG%" ^
  -DBUILD_SHARED_LIBS=OFF ^
  -DQJS_BUILD_LIBC=OFF ^
  -DQJS_BUILD_EXAMPLES=OFF
if errorlevel 1 (echo CMAKE CONFIGURE FAILED & exit /b 1)

cmake --build "%OUT%" --target qjs qjs_exe qjsc
if errorlevel 1 (echo BUILD FAILED & exit /b 1)

rem Embedding tests: link only against qjs.lib (no quickjs-libc). embed_test = API proof, bigscript = large-script probe.
for %%T in (embed_test bigscript) do (
    if exist "%HARNESS%\%%T.c" (
        %CC% %MFLAG% /nologo /O2 /MD /DNDEBUG /D_CRT_SECURE_NO_WARNINGS /I"%SRC%" "%HARNESS%\%%T.c" /Fo"%OUT%\%%T.obj" /Fe"%OUT%\%%T.exe" ^
            /link "%OUT%\qjs.lib" psapi.lib /STACK:8388608
        if errorlevel 1 (echo %%T BUILD FAILED & exit /b 1)
    )
)

echo BUILD OK: %OUT%
dir "%OUT%\qjs.lib" "%OUT%\qjs.exe" "%OUT%\embed_test.exe" 2>nul | findstr /i "qjs embed"
endlocal
