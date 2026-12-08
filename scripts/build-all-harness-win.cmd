@echo off
rem Rebuilds every harness variant that has an engine build. Run inside scripts\vsenv.cmd <x86|x64>:
rem   scripts\vsenv.cmd x86 scripts\build-all-harness-win.cmd x86
setlocal
set S=C:\proj\BoxTube\scripts
set ARCH=%1
call :one quickjs-ng "" ""
call :one escargot "" ""
if "%ARCH%"=="x86" (
  call :one escargot munmap ""
  call :one jsc "" cloop
) else (
  call :one jsc "" jit
  call :one jsc "" nojit
  call :one jsc "" jit-mi
  call :one jsc "" jit-slim
  call :one jsc "" jit-baseline
)
exit /b 0
:one
set ESCARGOT_VARIANT=%~2
set JSC_VARIANT=%~3
echo == %1 %~2 %~3 %ARCH%
call %S%\build-harness-win.cmd %1 %ARCH%
if errorlevel 1 echo FAILED %1 %~2 %~3 %ARCH%
exit /b 0
