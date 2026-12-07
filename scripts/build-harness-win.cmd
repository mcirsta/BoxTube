@echo off
rem Builds harness\native into build\harness\bt-<engine>-<arch>.exe
rem Usage (inside scripts\vsenv.cmd <arch>):  build-harness-win.cmd <engine> <x86|x64>
setlocal
set ENGINE=%1
set ARCH=%2
set ROOT=C:\proj\BoxTube
set SRC=%ROOT%\harness\native
set OUT=%ROOT%\build\harness
if not exist "%OUT%obj-%ENGINE%-%ARCH%" mkdir "%OUT%obj-%ENGINE%-%ARCH%"
if "%ARCH%"=="x86" (set M=-m32) else (set M=-m64)
set COMMON=/nologo /D_CRT_SECURE_NO_WARNINGS /O2 /EHsc /MD /DNDEBUG /std:c++17 %M% /I%SRC%
set SYSLIBS=winhttp.lib bcrypt.lib psapi.lib
if "%ENGINE%"=="quickjs-ng" (
  set INC=/I%ROOT%\engines\quickjs-ng
  set LIBS=%ROOT%\build\quickjs-ng\%ARCH%-clang\qjs.lib
  set ADAPTER=%SRC%\adapter_quickjs.cpp
)
if exist %ROOT%\scripts\harness-%ENGINE%.cmd call %ROOT%\scripts\harness-%ENGINE%.cmd %ARCH%
clang-cl %COMMON% %INC% %SRC%\main.cpp %SRC%\platform_win.cpp %ADAPTER% /Fo%OUT%\obj-%ENGINE%-%ARCH%\ /Fe%OUT%\bt-%ENGINE%-%ARCH%.exe /link %LIBS% %SYSLIBS% %LINKEXTRA%
exit /b %ERRORLEVEL%
