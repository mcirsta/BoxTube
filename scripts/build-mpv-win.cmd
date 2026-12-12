@echo off
rem Usage: vsenv.cmd x64 scripts\build-mpv-win.cmd [setup|reconfigure|build]
rem Builds libmpv (mpv 0.42.0) with clang-cl from third_party\mpv-0.42.0 into build\third_party\mpv-x64-build.
rem nodownload: configure must not fetch anything; sources are fetched beforehand (meson subprojects download -j 1).
rem AV1 in software through dav1d (BSD).
rem Slim: Direct3D 11 and OpenGL render APIs + WASAPI + D3D11VA decoding; no Vulkan, Lua, JavaScript.
rem Direct3D 11 needs shaderc and SPIRV-Cross: scripts\build-shaders-win.cmd first; patches\mpv\bt-shaders hands them to Meson.
set PATH=C:\proj\BoxTube\tools\nasm\nasm-3.02;%PATH%
set MESON=python -I -m mesonbuild.mesonmain
set B=build\third_party\mpv-x64-build
if "%1"=="build" goto build
set RECONF=
if "%1"=="reconfigure" set RECONF=--reconfigure
rem wipe: setup again from scratch (needed when a new subproject's options are added)
if "%1"=="wipe" set RECONF=--wipe
xcopy /e /i /y /q patches\mpv\bt-shaders third_party\mpv-0.42.0\subprojects\bt-shaders >nul || exit /b 1
copy /y patches\mpv\bt-shaders.wrap third_party\mpv-0.42.0\subprojects\ >nul || exit /b 1
rem dav1d (AV1 in software): third_party\_dl\dav1d-1.5.5.tar.xz unpacked into subprojects\dav1d-1.5.5
if not exist third_party\mpv-0.42.0\subprojects\dav1d-1.5.5 tar -xf third_party\_dl\dav1d-1.5.5.tar.xz -C third_party\mpv-0.42.0\subprojects || exit /b 1
copy /y patches\mpv\dav1d.wrap third_party\mpv-0.42.0\subprojects\ >nul || exit /b 1
%MESON% setup %RECONF% %B% third_party\mpv-0.42.0 --native-file scripts\mpv-clang-cl.ini --wrap-mode=nodownload --force-fallback-for=ffmpeg,libplacebo,libass,freetype2,fribidi,harfbuzz,zlib,shaderc,spirv-cross-c-shared,dav1d --buildtype=release ^
 -Ddefault_library=shared -Dffmpeg:default_library=static -Dlibplacebo:default_library=static -Dlibass:default_library=static ^
 -Dfreetype2:default_library=static -Dharfbuzz:default_library=static -Dfribidi:default_library=static -Dzlib:default_library=static ^
 -Dc_args=-DHAVE_DXGI_DEBUG_D3D11=1 -Dgpl=true -Dlibmpv=true -Dcplayer=true -Dtests=false ^
 -Dlua=disabled -Djavascript=disabled -Dvulkan=disabled -Dshaderc=enabled -Dspirv-cross=enabled -Dd3d11=enabled ^
 -Dlcms2=disabled -Dlibarchive=disabled -Drubberband=disabled -Dzimg=disabled -Duchardet=disabled -Diconv=disabled -Djpeg=disabled ^
 -Dvapoursynth=disabled -Damf=disabled -Dsubrandr=disabled -Dlibcurl=disabled -Dlibbluray=disabled -Ddvdnav=disabled -Dcdda=disabled ^
 -Dlibavdevice=disabled -Degl-angle=disabled -Dcaca=disabled -Dsixel=disabled -Dopenal=disabled -Dsdl2-audio=disabled -Dsdl2-video=disabled -Dsdl2-gamepad=disabled ^
 -Dgl=enabled -Dgl-win32=enabled -Dplain-gl=enabled -Dwasapi=enabled -Dd3d-hwaccel=enabled ^
 -Dlibplacebo:vulkan=disabled -Dlibplacebo:d3d11=enabled -Dlibplacebo:opengl=enabled -Dlibplacebo:shaderc=enabled -Dlibplacebo:glslang=disabled ^
 -Dlibplacebo:lcms=disabled -Dlibplacebo:demos=false -Dlibplacebo:tests=false ^
 -Dffmpeg:programs=disabled -Dffmpeg:tests=disabled -Dffmpeg:gpl=enabled -Dffmpeg:sdl2=disabled -Dffmpeg:vulkan=disabled -Dffmpeg:libdav1d=enabled ^
 -Ddav1d:default_library=static -Ddav1d:enable_tools=false -Ddav1d:enable_tests=false -Ddav1d:enable_examples=false ^
 -Dlibass:directwrite=enabled -Dlibass:fontconfig=disabled -Dlibass:test=disabled ^
 -Dharfbuzz:freetype=enabled -Dharfbuzz:tests=disabled -Dharfbuzz:docs=disabled -Dharfbuzz:utilities=disabled -Dharfbuzz:cpp_std=c++17 -Dharfbuzz:icu=disabled -Dharfbuzz:glib=disabled -Dharfbuzz:gobject=disabled -Dharfbuzz:cairo=disabled -Dharfbuzz:chafa=disabled ^
 -Dfreetype2:harfbuzz=disabled -Dfreetype2:png=disabled -Dfreetype2:bzip2=disabled -Dfreetype2:brotli=disabled ^
 -Dfribidi:docs=false -Dfribidi:tests=false -Dfribidi:bin=false || exit /b 1
if "%1"=="setup" exit /b 0
:build
ninja -C %B% || exit /b 1
python -I scripts\make-implib.py %B%\mpv-2.dll %B%\mpv-2.lib || exit /b 1
