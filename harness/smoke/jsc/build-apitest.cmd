@echo off
rem Usage: build-apitest.cmd <variant>   (x64-jit | x64-nojit | x64-cloop | x86-cloop)
rem Builds harness\smoke\jsc\apitest.c against the static JavaScriptCore of that variant.
rem Output: build\jsc\<variant>\bin\apitest.exe  (default 1 MB main-thread stack, unlike jsc.exe which uses /STACK:8MB)
setlocal
set ROOT=C:\proj\BoxTube
set V=%1
set B=%ROOT%\build\jsc\%V%
set VCARCH=x64
set ICULIB=%ROOT%\tools\icu\x64\lib64
set M=
set RT=x86_64
if "%V%"=="x86-cloop" (set VCARCH=x64_x86& set ICULIB=%ROOT%\tools\icu\x86\lib& set M=-m32& set RT=i386)
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" %VCARCH% >nul 2>nul
clang-cl %M% /nologo /O2 /MD /TC -D_CRT_SECURE_NO_WARNINGS -DSTATICALLY_LINKED_WITH_JavaScriptCore -DWIN32 ^
  -I"%B%\JavaScriptCore\Headers" -I"%B%\JavaScriptCore\PrivateHeaders" ^
  "%ROOT%\harness\smoke\jsc\apitest.c" /Fo"%B%\apitest.obj" /Fe"%B%\bin\apitest.exe" ^
  /link /INCREMENTAL:NO /OPT:REF "%B%\lib\JavaScriptCore.lib" "%B%\lib\WTF.lib" "%B%\lib\bmalloc.lib" ^
  "%ICULIB%\icudt.lib" "%ICULIB%\icuin.lib" "%ICULIB%\icuuc.lib" ^
  "%VCToolsInstallDir%..\..\Llvm\x64\lib\clang\22\lib\windows\clang_rt.builtins-%RT%.lib" ^
  DbgHelp.lib shlwapi.lib synchronization.lib winmm.lib ws2_32.lib psapi.lib kernel32.lib user32.lib advapi32.lib ole32.lib shell32.lib
exit /b %errorlevel%
