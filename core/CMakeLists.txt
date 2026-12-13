# BoxTube core library and btcli. Windows x64 for now: clang-cl (QuickJS-NG is built with it), prebuilt
# third-party libraries from build/third_party (scripts/build-mbedtls-win.cmd, build-curl-win.cmd).
cmake_minimum_required(VERSION 3.20)
project(boxtube_core CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
get_filename_component(BT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(BT_TP "${BT_ROOT}/build/third_party")
set(BT_QJS_LIB "${BT_ROOT}/build/quickjs-ng/x64-clang/qjs.lib" CACHE FILEPATH "QuickJS-NG static library")

add_library(boxtube_core STATIC
  src/bt_core.cpp src/bt_http.cpp src/bt_secret.cpp src/bt_chrome.cpp src/bt_net.cpp src/bt_download.cpp src/bt_sabr.cpp src/bt_sponsor.cpp
  ${BT_ROOT}/harness/native/adapter_quickjs.cpp ${BT_ROOT}/harness/native/platform_win.cpp)
target_include_directories(boxtube_core PUBLIC include PRIVATE ${BT_ROOT}/engines/quickjs-ng ${BT_ROOT}/harness/native ${BT_TP}/curl-x64/include)
# mbedTLS is built with threading (core/mbedtls/threading_alt.h); every user of its headers needs the same defines.
target_include_directories(boxtube_core PRIVATE ${BT_ROOT}/core/mbedtls ${BT_TP}/mbedtls-x64/include)
target_compile_definitions(boxtube_core PRIVATE CURL_STATICLIB _CRT_SECURE_NO_WARNINGS NDEBUG MBEDTLS_THREADING_C MBEDTLS_THREADING_ALT)
# FFmpeg for downloads (bt_download.cpp): joining video and audio, MP3. Its own small build (scripts/build-ffmpeg-dl-win.cmd).
set(BT_FFMPEG_SRC "${BT_ROOT}/third_party/mpv-0.42.0/subprojects/ffmpeg")
set(BT_FFMPEG_BUILD "${BT_TP}/ffmpeg-dl-x64")
set_source_files_properties(src/bt_download.cpp src/bt_sponsor.cpp PROPERTIES INCLUDE_DIRECTORIES "${BT_FFMPEG_BUILD};${BT_FFMPEG_SRC}")
target_link_libraries(boxtube_core PUBLIC ${BT_FFMPEG_BUILD}/libavformat.a ${BT_FFMPEG_BUILD}/libavcodec.a ${BT_FFMPEG_BUILD}/libswresample.a ${BT_FFMPEG_BUILD}/libavutil.a
  user32 mfplat mfuuid ole32 strmiids)
target_link_libraries(boxtube_core PUBLIC ${BT_QJS_LIB} ${BT_TP}/curl-x64/lib/libcurl.lib
  ${BT_TP}/curldeps-x64/lib/nghttp2.lib ${BT_TP}/curldeps-x64/lib/brotlidec.lib ${BT_TP}/curldeps-x64/lib/brotlicommon.lib ${BT_TP}/curldeps-x64/lib/zs.lib
  ${BT_TP}/mbedtls-x64/lib/mbedtls.lib ${BT_TP}/mbedtls-x64/lib/mbedx509.lib ${BT_TP}/mbedtls-x64/lib/tfpsacrypto.lib
  ws2_32 crypt32 bcrypt advapi32 iphlpapi secur32 winhttp psapi)

add_executable(btcli cli/btcli.cpp)
target_link_libraries(btcli PRIVATE boxtube_core)
