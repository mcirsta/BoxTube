@echo off
rem Builds tools\icu-static\x64: static icuuc.lib / icuin.lib (clang-cl, /MD) from tools\icu-src (icu4c-79.1-sources.tgz)
rem and icudt.lib holding a filtered icudt79l.dat (items in keep-items.txt only), embedded as symbol icudt79_dat.
rem Uses the prebuilt ICU tools (icupkg, genrb, genccode) from tools\icu\x64\bin64.
setlocal EnableDelayedExpansion
set ROOT=C:\proj\BoxTube
set HERE=%~dp0
set SRC=%ROOT%\tools\icu-src\icu\source
set OUT=%ROOT%\tools\icu-static\x64
set BLD=%ROOT%\tools\icu-static\build
set DATA=%ROOT%\tools\icu-static\data
set T=%ROOT%\tools\icu\x64\bin64
call "C:\Program Files (x86)\Microsoft Visual Studio\18\BuildTools\VC\Auxiliary\Build\vcvarsall.bat" x64 >nul 2>nul
set PATH=%ROOT%\tools\python;%PATH%
if "%1"=="data" goto data
cmake -S "%HERE%." -B "%BLD%" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=clang-cl "-DICU_SOURCE=%SRC:\=/%" || exit /b 1
cmake --build "%BLD%" -j 12 || exit /b 1
if not exist "%OUT%\lib" mkdir "%OUT%\lib"
if not exist "%OUT%\include\unicode" mkdir "%OUT%\include\unicode"
copy /y "%BLD%\icuuc.lib" "%OUT%\lib\" >nul
copy /y "%BLD%\icuin.lib" "%OUT%\lib\" >nul
copy /y "%SRC%\common\unicode\*.h" "%OUT%\include\unicode\" >nul
copy /y "%SRC%\i18n\unicode\*.h" "%OUT%\include\unicode\" >nul
:data
if not exist "%DATA%\min" mkdir "%DATA%\min"
python -I "%HERE%filter-data.py" "%SRC%\data\in\icudt79l.dat" "%HERE%keep-items.txt" "%DATA%\min" "%T%" || exit /b 1
rem genccode needs an existing object file to copy the COFF machine type from
for /f "delims=" %%F in ('dir /s /b "%BLD%\ztrans.cpp.obj"') do set ARCHOBJ=%%F
"%T%\genccode.exe" -n icudt79 -e icudt79 -o -m "!ARCHOBJ!" -d "%DATA%\min" "%DATA%\min\icudt79l.dat" || exit /b 1
del "%OUT%\lib\icudt.lib" 2>nul
llvm-lib /nologo /out:"%OUT%\lib\icudt.lib" "%DATA%\min\icudt79l_dat.obj" || exit /b 1
dir "%DATA%\min\icudt79l.dat" "%OUT%\lib" | findstr /i "icu"
