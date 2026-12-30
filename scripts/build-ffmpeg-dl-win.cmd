@echo off
rem Usage: vsenv.cmd x64 scripts\build-ffmpeg-dl-win.cmd [setup|reconfigure|wipe|build]
rem A small static FFmpeg for downloads (core/src/bt_download.cpp) and our own player (app/native-win), from the Meson port
rem (third_party\mpv-0.42.0\subprojects\ffmpeg: the folder is from when BoxTube played with mpv) into build\third_party\ffmpeg-dl-x64.
rem Everything off, then only what joining and MP3 need: reading MP4/WebM parts, writing MP4, M4A, MKV, MP3 and Opus,
rem the AAC and Opus decoders and Windows' own MP3 encoder (Media Foundation, which needs d3d11va). LGPL (no GPL parts).
rem The player: H.264, VP9 and AV1 by the graphics card (d3d11va), H.264 and VP9 also in software (AV1: dav1d, build-dav1d-win.cmd),
rem and MPEG-TS for broadcasts.
rem What each writer needs is listed too (mov: rtp, ac3 parser; matroska: pgs merge): the port does not add it by itself.
set PATH=C:\proj\BoxTube\tools\nasm\nasm-3.02;%PATH%
node patches\ffmpeg\apply-mov-seek-last-fragment.mjs third_party\mpv-0.42.0\subprojects\ffmpeg || exit /b 1
set MESON=python -I -m mesonbuild.mesonmain
set B=build\third_party\ffmpeg-dl-x64
if "%1"=="build" goto build
set RECONF=
if "%1"=="reconfigure" set RECONF=--reconfigure
if "%1"=="wipe" set RECONF=--wipe
%MESON% setup %RECONF% %B% third_party\mpv-0.42.0\subprojects\ffmpeg --native-file scripts\mpv-clang-cl.ini --buildtype=release ^
 --auto-features=disabled -Ddefault_library=static -Dprograms=disabled -Dtests=disabled -Dw32threads=enabled ^
 -Davcodec=enabled -Davformat=enabled -Dswresample=enabled -Davdevice=disabled -Davfilter=disabled -Dswscale=disabled ^
 -Dmediafoundation=enabled -Dd3d11va=enabled -Dfile_protocol=enabled -Dmov_demuxer=enabled -Dmatroska_demuxer=enabled ^
 -Dmov_muxer=enabled -Dmp4_muxer=enabled -Dipod_muxer=enabled -Drtp_muxer=enabled -Dac3_parser=enabled -Dpgs_frame_merge_bsf=enabled -Dmatroska_muxer=enabled -Dmp3_muxer=enabled -Dogg_muxer=enabled -Dopus_muxer=enabled ^
 -Daac_decoder=enabled -Dopus_decoder=enabled -Dmp3_mf_encoder=enabled -Daac_adtstoasc_bsf=enabled -Dvp9_superframe_bsf=enabled ^
 -Dx86asm=enabled -Dh264_decoder=enabled -Dvp9_decoder=enabled -Dav1_decoder=enabled -Dh264_parser=enabled -Dvp9_parser=enabled -Dav1_parser=enabled -Daac_parser=enabled ^
 -Dh264_d3d11va_hwaccel=enabled -Dh264_d3d11va2_hwaccel=enabled -Dvp9_d3d11va_hwaccel=enabled -Dvp9_d3d11va2_hwaccel=enabled -Dav1_d3d11va_hwaccel=enabled -Dav1_d3d11va2_hwaccel=enabled ^
 -Dmpegts_demuxer=enabled -Dextract_extradata_bsf=enabled -Dvp9_superframe_split_bsf=enabled || exit /b 1
if "%1"=="setup" exit /b 0
:build
ninja -C %B% || exit /b 1
