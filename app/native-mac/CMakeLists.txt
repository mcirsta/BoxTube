# The macOS player on its own: a test app (BoxTubeNative --test) and checks. BoxTube itself builds the player's sources
# from app/desktop. scripts/build-native-mac.sh
cmake_minimum_required(VERSION 3.21)
if(NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET 14.4 CACHE STRING "Qt 6.12's minimum")
endif()
project(boxtube_native LANGUAGES C CXX OBJCXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
get_filename_component(BT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/../.." ABSOLUTE)
find_package(Qt6 6.5 REQUIRED COMPONENTS Quick QuickControls2)
qt_standard_project_setup(REQUIRES 6.5)
add_subdirectory(${BT_ROOT}/core ${CMAKE_BINARY_DIR}/core)
set(BT_DAV1D ${BT_ROOT}/third_party/dav1d-1.5.5/include)
set(BT_FFMPEG_INCLUDES ${BT_ROOT}/build/third_party/ffmpeg-dl ${BT_ROOT}/third_party/ffmpeg)

qt_add_executable(boxtube_native MACOSX_BUNDLE main.mm nativeplayer.mm nativeplayer.h nativevideoitem.mm nativevideoitem.h nativesurface.mm nativesurface.h videodecoder.mm videodecoder.h decoderfreeze.mm decoderfreeze.h vp9feed.cpp vp9feed.h)
set_source_files_properties(main.mm nativeplayer.mm videodecoder.mm decoderfreeze.mm nativevideoitem.mm nativesurface.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
set_target_properties(boxtube_native PROPERTIES OUTPUT_NAME BoxTubeNative MACOSX_BUNDLE_GUI_IDENTIFIER io.github.mcirsta.boxtube.native MACOSX_BUNDLE_BUNDLE_NAME "BoxTube native (prototype)")
qt_add_qml_module(boxtube_native URI BoxTubeNative VERSION 1.0 QML_FILES Prototype.qml)
target_compile_definitions(boxtube_native PRIVATE BT_ROOT="${BT_ROOT}")
target_include_directories(boxtube_native PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${BT_FFMPEG_INCLUDES} ${BT_DAV1D})
target_link_libraries(boxtube_native PRIVATE Qt6::Quick Qt6::QuickControls2 boxtube_core
  ${BT_ROOT}/build/third_party/dav1d/src/libdav1d.a
  "-framework AppKit" "-framework AVFoundation" "-framework QuartzCore" "-framework VideoToolbox" "-framework CoreMedia" "-framework CoreVideo" "-framework IOKit")

# decodecheck <file> <packets>: the decoders against each other; vp9check: what Apple's VP9 decoder is fed.
add_executable(decodecheck decodecheck.mm videodecoder.mm decoderfreeze.mm vp9feed.cpp)
add_executable(vp9check vp9check.mm vp9feed.cpp)
set_source_files_properties(decodecheck.mm vp9check.mm PROPERTIES COMPILE_OPTIONS -fobjc-arc)
foreach(check decodecheck vp9check)
  target_include_directories(${check} PRIVATE ${CMAKE_CURRENT_SOURCE_DIR} ${BT_FFMPEG_INCLUDES} ${BT_DAV1D})
  target_link_libraries(${check} PRIVATE boxtube_core ${BT_ROOT}/build/third_party/dav1d/src/libdav1d.a
    "-framework Foundation" "-framework VideoToolbox" "-framework CoreMedia" "-framework CoreVideo" "-framework IOKit")
endforeach()
