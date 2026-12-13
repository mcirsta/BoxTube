@echo off
rem Usage: vsenv.cmd x64 scripts\build-curl-win.cmd   Builds libcurl (static, HTTPS only, mbedTLS) into build\third_party\curl-x64,
rem with HTTP/2 (nghttp2) and gzip and brotli answers (zlib, brotli): those three static, into build\third_party\curldeps-x64.
rem Threading on (core/mbedtls/threading_alt.h): mbedTLS, curl and the core must agree. CFLAGS is read on the first configure only.
set DEPS=%CD%\build\third_party\curldeps-x64
set COMMON=-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=%DEPS% -DCMAKE_POLICY_DEFAULT_CMP0091=NEW -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL

rem zlib: the copy that came with mpv's sources
cmake -S third_party\mpv-0.42.0\subprojects\zlib-1.3.2 -B build\third_party\zlib-x64-build %COMMON% -DZLIB_BUILD_SHARED=OFF -DZLIB_BUILD_STATIC=ON -DZLIB_BUILD_TESTING=OFF || exit /b 1
cmake --build build\third_party\zlib-x64-build || exit /b 1
cmake --install build\third_party\zlib-x64-build || exit /b 1
cmake -S third_party\brotli-1.2.1 -B build\third_party\brotli-x64-build %COMMON% -DBUILD_SHARED_LIBS=OFF -DBROTLI_DISABLE_TESTS=ON -DBROTLI_BUILD_TOOLS=OFF || exit /b 1
cmake --build build\third_party\brotli-x64-build || exit /b 1
cmake --install build\third_party\brotli-x64-build || exit /b 1
cmake -S third_party\nghttp2-1.71.0 -B build\third_party\nghttp2-x64-build %COMMON% -DENABLE_LIB_ONLY=ON -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DENABLE_DOC=OFF -DBUILD_TESTING=OFF || exit /b 1
cmake --build build\third_party\nghttp2-x64-build || exit /b 1
cmake --install build\third_party\nghttp2-x64-build || exit /b 1
for %%f in (zlibstatic.lib zs.lib zlib.lib) do if exist %DEPS%\lib\%%f set ZLIB_LIB=%DEPS%\lib\%%f

if exist build\third_party\curl-x64-build\CMakeCache.txt findstr /c:"NGHTTP2_STATICLIB" build\third_party\curl-x64-build\CMakeCache.txt >nul || rmdir /s /q build\third_party\curl-x64-build 2>nul
set CFLAGS=/DMBEDTLS_THREADING_C /DMBEDTLS_THREADING_ALT /I%CD%\core\mbedtls /DNGHTTP2_STATICLIB
cmake -S third_party\curl-8.24.0 -B build\third_party\curl-x64-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=%CD%\build\third_party\curl-x64 ^
 -DCMAKE_PREFIX_PATH=%CD%\build\third_party\mbedtls-x64;%DEPS% -DMBEDTLS_INCLUDE_DIR=%CD%\build\third_party\mbedtls-x64\include ^
 -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_CURL_EXE=ON -DBUILD_TESTING=OFF -DBUILD_EXAMPLES=OFF -DBUILD_LIBCURL_DOCS=OFF -DBUILD_MISC_DOCS=OFF -DENABLE_CURL_MANUAL=OFF ^
 -DCURL_USE_MBEDTLS=ON -DCURL_USE_SCHANNEL=OFF -DCURL_USE_OPENSSL=OFF -DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF -DUSE_LIBIDN2=OFF -DUSE_WIN32_IDN=OFF -DCURL_ZSTD=OFF ^
 -DUSE_NGHTTP2=ON -DNGHTTP2_INCLUDE_DIR=%DEPS%\include -DNGHTTP2_LIBRARY=%DEPS%\lib\nghttp2.lib ^
 -DCURL_ZLIB=ON -DZLIB_INCLUDE_DIR=%DEPS%\include -DZLIB_LIBRARY=%ZLIB_LIB% ^
 -DCURL_BROTLI=ON -DBROTLI_INCLUDE_DIR=%DEPS%\include -DBROTLICOMMON_LIBRARY=%DEPS%\lib\brotlicommon.lib -DBROTLIDEC_LIBRARY=%DEPS%\lib\brotlidec.lib ^
 -DHTTP_ONLY=ON -DCURL_DISABLE_LDAP=ON -DCURL_DISABLE_NTLM=ON -DCURL_DISABLE_KERBEROS_AUTH=ON -DCURL_DISABLE_NEGOTIATE_AUTH=ON -DCURL_DISABLE_AWS=ON -DENABLE_UNICODE=ON ^
 -DCMAKE_POLICY_DEFAULT_CMP0091=NEW -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL || exit /b 1
cmake --build build\third_party\curl-x64-build || exit /b 1
cmake --install build\third_party\curl-x64-build || exit /b 1
