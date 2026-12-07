@echo off
rem Usage: build-jsitest.cmd <x86|x64> [builddir-suffix]   (statically links hermesvm_a with the runtime compiler)
setlocal
set ARCH=%1
if "%ARCH%"=="" set ARCH=x86
set ROOT=C:\proj\BoxTube
set SRC=%ROOT%\engines\hermes
set B=%ROOT%\build\hermes\%ARCH%%2
if "%ARCH%"=="x86" (set VCARCH=x64_x86) else (set VCARCH=x64)
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" %VCARCH% >nul
if not exist "%B%\API\hermes\compileJS.lib" (cmake --build "%B%" -j 8 --target compileJS hermesvm_a jsi || exit /b 1)
if not exist "%B%\jsitest" mkdir "%B%\jsitest"
set DEFS=-DHERMESVM_BOXED_DOUBLES -DHERMESVM_EXCEPTION_ON_OOM -DSTATIC_HERMES -DNDEBUG -D_CRT_SECURE_NO_WARNINGS
if "%ARCH%"=="x64" set DEFS=%DEFS% -DHERMESVM_COMPRESSED_POINTERS -DHERMESVM_CONTIGUOUS_HEAP
cl /nologo /std:c++20 /O2 /MD /EHsc %DEFS% ^
  -I"%SRC%\API" -I"%SRC%\API\jsi" -I"%SRC%\public" -I"%SRC%\include" -I"%B%\lib\config" ^
  "%ROOT%\harness\smoke\hermes\jsitest.cpp" /Fo"%B%\jsitest\jsitest.obj" /Fe"%B%\jsitest\jsitest.exe" ^
  /link /INCREMENTAL:NO /WHOLEARCHIVE:hermesNapi ^
  "%B%\API\hermes\compileJS.lib" "%B%\lib\hermesvm_a.lib" "%B%\API\napi\hermesNapi.lib" "%B%\lib\VM\hermesVMRuntime.lib" ^
  "%B%\API\hermes\hermesapi.lib" "%B%\public\hermes\Public\hermesPublic.lib" ^
  "%B%\external\boost\boost_1_86_0\libs\context\boost_context.lib" "%B%\jsi\jsi.lib" ^
  winmm.lib psapi.lib advapi32.lib ole32.lib shell32.lib user32.lib || exit /b 1
echo JSITEST OK: %B%\jsitest\jsitest.exe
