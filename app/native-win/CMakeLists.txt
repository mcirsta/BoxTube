# The Windows player on its own: a test window (boxtube_native.exe --files video.mp4). scripts\build-native-win.cmd
cmake_minimum_required(VERSION 3.21)
project(boxtube_native LANGUAGES C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
get_filename_component(BT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
set(BT_TP ${BT_ROOT}/build/third_party)
set(BT_FFMPEG ${BT_TP}/ffmpeg-dl-x64)
find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickPrivate GuiPrivate)
qt_standard_project_setup(REQUIRES 6.5)
qt_add_executable(boxtube_native main.cpp videoitem.h nativeplayer.cpp nativeplayer.h nativesurface.cpp nativesurface.h d3d11video.cpp d3d11video.h screen.cpp screen.h sound.cpp sound.h
  ../player/reader.h ../player/log.cpp ../player/tempo.cpp ../player/tempo.h ../player/videodecoder.cpp ../player/videodecoder.h)
qt_add_qml_module(boxtube_native URI BoxTubeNative VERSION 1.0 QML_FILES Prototype.qml)
target_include_directories(boxtube_native PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${BT_FFMPEG} ${BT_ROOT}/third_party/mpv-0.42.0/subprojects/ffmpeg
  ${BT_ROOT}/third_party/mpv-0.42.0/subprojects/dav1d-1.5.5/include ${BT_TP}/dav1d-x64/include)
target_compile_definitions(boxtube_native PRIVATE _CRT_SECURE_NO_WARNINGS NOMINMAX)
target_link_libraries(boxtube_native PRIVATE Qt6::Quick Qt6::QuickPrivate Qt6::GuiPrivate
  ${BT_FFMPEG}/libavformat.a ${BT_FFMPEG}/libavcodec.a ${BT_FFMPEG}/libswresample.a ${BT_FFMPEG}/libavutil.a ${BT_TP}/dav1d-x64/src/libdav1d.a
  d3d11 dxgi dxguid dcomp d3dcompiler dwmapi avrt user32 mfplat mfuuid ole32 strmiids bcrypt)
