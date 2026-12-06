@echo off
rem Usage: vsenv.cmd <x86|x64> <command...>   Runs a command inside the MSVC environment with project tools on PATH.
set ARCH=%1
shift
if "%ARCH%"=="x86" (set VCARCH=x64_x86) else (set VCARCH=x64)
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" %VCARCH% >nul
set PATH=C:\proj\BoxTube\tools\node;C:\proj\BoxTube\tools\python;%PATH%
set CMD_LINE=
:loop
if "%~1"=="" goto run
set CMD_LINE=%CMD_LINE% %1
shift
goto loop
:run
%CMD_LINE%
