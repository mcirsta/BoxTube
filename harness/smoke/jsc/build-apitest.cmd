@echo off
rem Usage: build-apitest.cmd <variant>
rem   variants: x64-jit | x64-nojit | x64-cloop | x86-cloop | x64-jit-mi | x64-jit-slim | x64-jit-baseline
rem Builds harness\smoke\jsc\apitest.c against the static JavaScriptCore of that variant.
rem Output: build\jsc\<variant>\bin\apitest.exe  (default 1 MB main-thread stack, unlike jsc.exe which uses /STACK:8MB)
setlocal
set ROOT=C:\proj\BoxTube
set V=%1
set B=%ROOT%\build\jsc\%V%
set VCARCH=x64
set ICULIB=%ROOT%\tools\icu\x64\lib64
set M=
set X86=0
set MIMALLOC=0
set LINKOPT=/OPT:REF
if "%V%"=="x86-cloop" set VCARCH=x64_x86
if "%V%"=="x86-cloop" set ICULIB=%ROOT%\tools\icu\x86\lib
if "%V%"=="x86-cloop" set M=-m32
if "%V%"=="x86-cloop" set X86=1
if "%V%"=="x86-cloop" set MIMALLOC=1
if "%V%"=="x64-jit-mi" set MIMALLOC=1
if "%V%"=="x64-jit-slim" set MIMALLOC=1
if "%V%"=="x64-jit-baseline" set MIMALLOC=1
rem slim variants: static ICU with embedded minimal data (no ICU DLLs at runtime)
if "%V%"=="x64-jit-slim" set ICULIB=%ROOT%\tools\icu-static\x64\lib
if "%V%"=="x64-jit-baseline" set ICULIB=%ROOT%\tools\icu-static\x64\lib
if "%V%"=="x64-jit-slim" set LINKOPT=/OPT:REF /OPT:SAFEICF
if "%V%"=="x64-jit-baseline" set LINKOPT=/OPT:REF /OPT:SAFEICF
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" %VCARCH% >nul 2>nul
rem x64 needs compiler-rt builtins (__int128 helpers); i686 does not (and the VS LLVM toolset ships none for i386)
set RT="%VCToolsInstallDir%..\..\Llvm\x64\lib\clang\22\lib\windows\clang_rt.builtins-x86_64.lib"
if "%X86%"=="1" set RT=
rem with USE_MIMALLOC the mimalloc object is not inside any .lib and must be linked explicitly
set MI=
if "%MIMALLOC%"=="1" set MI="%B%\Source\bmalloc\mimalloc\mimalloc\CMakeFiles\mimalloc-obj.dir\src\static.c.obj" bcrypt.lib
clang-cl %M% /nologo /O2 /MD /TC -D_CRT_SECURE_NO_WARNINGS -DSTATICALLY_LINKED_WITH_JavaScriptCore -DWIN32 ^
  -I"%B%\JavaScriptCore\Headers" -I"%B%\JavaScriptCore\PrivateHeaders" ^
  "%ROOT%\harness\smoke\jsc\apitest.c" /Fo"%B%\apitest.obj" /Fe"%B%\bin\apitest.exe" ^
  /link /INCREMENTAL:NO %LINKOPT% "%B%\lib\JavaScriptCore.lib" "%B%\lib\WTF.lib" "%B%\lib\bmalloc.lib" ^
  "%ICULIB%\icuin.lib" "%ICULIB%\icuuc.lib" "%ICULIB%\icudt.lib" %RT% %MI% ^
  DbgHelp.lib shlwapi.lib synchronization.lib winmm.lib ws2_32.lib psapi.lib kernel32.lib user32.lib advapi32.lib ole32.lib shell32.lib
exit /b %errorlevel%
