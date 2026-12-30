# BoxTube core library and btcli. Windows x64, macOS and Linux (the system's libraries). Windows: clang-cl (QuickJS-NG is built with it), prebuilt
# third-party libraries from build/third_party (scripts/build-mbedtls-win.cmd, build-curl-win.cmd).
cmake_minimum_required(VERSION 3.20)
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET 14.4 CACHE STRING "Qt 6.12's minimum")
endif()
project(boxtube_core CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreadedDLL")
get_filename_component(BT_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/.." ABSOLUTE)
set(BT_TP "${BT_ROOT}/build/third_party${BT_MAC_SUFFIX}")   # BT_MAC_SUFFIX: -arm64 or -x86_64 when building for the other kind of Mac
if(APPLE)
  # macOS: the libraries of scripts/build-deps-mac.sh
  set(CMAKE_CXX_VISIBILITY_PRESET hidden)
  set(BT_FFMPEG_SRC "${BT_ROOT}/third_party/ffmpeg")
  set(BT_FFMPEG_BUILD "${BT_TP}/ffmpeg-dl")
  add_library(boxtube_core STATIC
    src/bt_core.cpp src/bt_http.cpp src/bt_secret.cpp src/bt_chrome.cpp src/bt_net.cpp src/bt_download.cpp src/bt_sabr.cpp src/bt_sponsor.cpp src/bt_thread_mac.cpp src/bt_chrome_posix.cpp src/bt_seal_mac.cpp
    ${BT_ROOT}/harness/native/adapter_quickjs.cpp ${BT_ROOT}/harness/native/platform_posix.cpp)
  target_include_directories(boxtube_core PUBLIC include PRIVATE ${BT_ROOT}/engines/quickjs-ng ${BT_ROOT}/harness/native ${BT_TP}/curl/include ${BT_TP}/mbedtls/include)
  target_compile_definitions(boxtube_core PRIVATE CURL_STATICLIB NDEBUG MBEDTLS_THREADING_C MBEDTLS_THREADING_PTHREAD)
  # Every std::thread of the core and the app gets a larger stack (src/bt_thread_mac.cpp).
  target_compile_definitions(boxtube_core PUBLIC pthread_create=bt_pthread_create)
  set_source_files_properties(src/bt_thread_mac.cpp PROPERTIES COMPILE_OPTIONS "-Upthread_create")
  set_source_files_properties(src/bt_download.cpp src/bt_sponsor.cpp PROPERTIES INCLUDE_DIRECTORIES "${BT_FFMPEG_BUILD};${BT_FFMPEG_SRC}")
  target_link_libraries(boxtube_core PUBLIC
    ${BT_FFMPEG_BUILD}/libavformat.a ${BT_FFMPEG_BUILD}/libavcodec.a ${BT_FFMPEG_BUILD}/libswresample.a ${BT_FFMPEG_BUILD}/libavutil.a ${BT_TP}/lame/lib/libmp3lame.a
    ${BT_ROOT}/build/quickjs-ng/mac${BT_MAC_SUFFIX}/libqjs.a ${BT_TP}/curl/lib/libcurl.a
    ${BT_TP}/curldeps/lib/libnghttp2.a ${BT_TP}/curldeps/lib/libbrotlidec.a ${BT_TP}/curldeps/lib/libbrotlicommon.a z
    ${BT_TP}/mbedtls/lib/libmbedtls.a ${BT_TP}/mbedtls/lib/libmbedx509.a ${BT_TP}/mbedtls/lib/libtfpsacrypto.a
    "-framework CoreFoundation" "-framework SystemConfiguration" "-framework Security" "-framework CoreServices" "-framework CoreGraphics" sqlite3)
elseif(UNIX)
  # Linux: the system's libraries. QuickJS-NG too where a package is made (BT_SYSTEM_QUICKJS, packaging/arch); else from its
  # source, at the version of the other systems (scripts/fetch-deps-linux.sh)
  enable_language(C)
  option(BT_SYSTEM_QUICKJS "Use the QuickJS-NG that is installed" OFF)
  if(BT_SYSTEM_QUICKJS)
    find_package(qjs CONFIG REQUIRED)
  else()
    set(BT_QJS_SRC "${BT_ROOT}/engines/quickjs-ng" CACHE PATH "QuickJS-NG's source")
    if(NOT EXISTS ${BT_QJS_SRC}/quickjs.h)
      message(FATAL_ERROR "QuickJS-NG is not in ${BT_QJS_SRC}: run scripts/fetch-deps-linux.sh, or give -DBT_SYSTEM_QUICKJS=ON for the installed one")
    endif()
    set(BUILD_SHARED_LIBS OFF)
    set(QJS_BUILD_LIBC OFF CACHE BOOL "" FORCE)
    set(QJS_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
    add_subdirectory(${BT_QJS_SRC} ${CMAKE_CURRENT_BINARY_DIR}/quickjs-ng EXCLUDE_FROM_ALL)
  endif()
  find_package(PkgConfig REQUIRED)
  find_package(Threads REQUIRED)
  pkg_check_modules(BT_CORE REQUIRED IMPORTED_TARGET libcurl libavformat libavcodec libswresample libavutil sqlite3 libsecret-1 libcrypto)
  add_library(boxtube_core STATIC
    src/bt_core.cpp src/bt_http.cpp src/bt_secret.cpp src/bt_chrome.cpp src/bt_net.cpp src/bt_download.cpp src/bt_sabr.cpp src/bt_sponsor.cpp src/bt_chrome_posix.cpp src/bt_seal_linux.cpp
    ${BT_ROOT}/harness/native/adapter_quickjs.cpp ${BT_ROOT}/harness/native/platform_posix.cpp)
  target_include_directories(boxtube_core PUBLIC include PRIVATE ${BT_ROOT}/harness/native)
  target_compile_definitions(boxtube_core PRIVATE NDEBUG)
  target_link_libraries(boxtube_core PRIVATE qjs PUBLIC PkgConfig::BT_CORE Threads::Threads)
else()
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
endif()

add_executable(btcli cli/btcli.cpp)
target_link_libraries(btcli PRIVATE boxtube_core)
