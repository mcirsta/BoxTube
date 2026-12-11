@echo off
rem Usage: vsenv.cmd x64 scripts\build-mpv-win.cmd [setup|build]
rem Builds libmpv (mpv 0.42.0) with clang-cl from third_party\mpv-0.42.0 into build\third_party\mpv-x64-build.
rem nodownload: configure must not fetch anything; sources are fetched beforehand (meson subprojects download -j 1).
rem Slim: OpenGL render API + WASAPI + D3D11VA decoding; no Vulkan, shaderc, Lua, JavaScript.
set PATH=C:\proj\BoxTube\tools\nasm\nasm-3.02;%PATH%
set MESON=python -I -m mesonbuild.mesonmain
set B=build\third_party\mpv-x64-build
if "%1"=="build" goto build
%MESON% setup %B% third_party\mpv-0.42.0 --native-file scripts\mpv-clang-cl.ini --wrap-mode=nodownload --force-fallback-for=ffmpeg,libplacebo,libass,freetype2,fribidi,harfbuzz,zlib --buildtype=release ^
 -Ddefault_library=shared -Dffmpeg:default_library=static -Dlibplacebo:default_library=static -Dlibass:default_library=static ^
 -Dfreetype2:default_library=static -Dharfbuzz:default_library=static -Dfribidi:default_library=static -Dzlib:default_library=static ^
 -Dc_args=-DHAVE_DXGI_DEBUG_D3D11=1 -Dgpl=true -Dlibmpv=true -Dcplayer=true -Dtests=false ^
 -Dlua=disabled -Djavascript=disabled -Dvulkan=disabled -Dshaderc=disabled -Dspirv-cross=disabled -Dd3d11=disabled ^
 -Dlcms2=disabled -Dlibarchive=disabled -Drubberband=disabled -Dzimg=disabled -Duchardet=disabled -Diconv=disabled -Djpeg=disabled ^
 -Dvapoursynth=disabled -Damf=disabled -Dsubrandr=disabled -Dlibcurl=disabled -Dlibbluray=disabled -Ddvdnav=disabled -Dcdda=disabled ^
 -Dlibavdevice=disabled -Degl-angle=disabled -Dcaca=disabled -Dsixel=disabled -Dopenal=disabled -Dsdl2-audio=disabled -Dsdl2-video=disabled -Dsdl2-gamepad=disabled ^
 -Dgl=enabled -Dgl-win32=enabled -Dplain-gl=enabled -Dwasapi=enabled -Dd3d-hwaccel=enabled ^
 -Dlibplacebo:vulkan=disabled -Dlibplacebo:d3d11=disabled -Dlibplacebo:opengl=enabled -Dlibplacebo:shaderc=disabled -Dlibplacebo:glslang=disabled ^
 -Dlibplacebo:lcms=disabled -Dlibplacebo:demos=false -Dlibplacebo:tests=false ^
 -Dffmpeg:programs=disabled -Dffmpeg:tests=disabled -Dffmpeg:gpl=enabled -Dffmpeg:sdl2=disabled -Dffmpeg:vulkan=disabled ^
 -Dlibass:directwrite=enabled -Dlibass:fontconfig=disabled -Dlibass:test=disabled ^
 -Dharfbuzz:freetype=enabled -Dharfbuzz:tests=disabled -Dharfbuzz:docs=disabled -Dharfbuzz:utilities=disabled -Dharfbuzz:cpp_std=c++17 -Dharfbuzz:icu=disabled -Dharfbuzz:glib=disabled -Dharfbuzz:gobject=disabled -Dharfbuzz:cairo=disabled -Dharfbuzz:chafa=disabled ^
 -Dfreetype2:harfbuzz=disabled -Dfreetype2:png=disabled -Dfreetype2:bzip2=disabled -Dfreetype2:brotli=disabled ^
 -Dfribidi:docs=false -Dfribidi:tests=false -Dfribidi:bin=false || exit /b 1
if "%1"=="setup" exit /b 0
:build
ninja -C %B% || exit /b 1
