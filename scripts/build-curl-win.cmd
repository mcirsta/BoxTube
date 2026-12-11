@echo off
rem Usage: vsenv.cmd x64 scripts\build-curl-win.cmd   Builds libcurl (static, HTTPS only, mbedTLS) into build\third_party\curl-x64.
rem Threading on (core/mbedtls/threading_alt.h): mbedTLS, curl and the core must agree. CFLAGS is read on the first configure only.
if exist build\third_party\curl-x64-build\CMakeCache.txt findstr /c:"MBEDTLS_THREADING_ALT" build\third_party\curl-x64-build\CMakeCache.txt >nul || rmdir /s /q build\third_party\curl-x64-build 2>nul
set CFLAGS=/DMBEDTLS_THREADING_C /DMBEDTLS_THREADING_ALT /I%CD%\core\mbedtls
cmake -S third_party\curl-8.24.0 -B build\third_party\curl-x64-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=%CD%\build\third_party\curl-x64 ^
 -DCMAKE_PREFIX_PATH=%CD%\build\third_party\mbedtls-x64 -DMBEDTLS_INCLUDE_DIR=%CD%\build\third_party\mbedtls-x64\include ^
 -DBUILD_SHARED_LIBS=OFF -DBUILD_STATIC_LIBS=ON -DBUILD_CURL_EXE=ON -DBUILD_TESTING=OFF -DBUILD_EXAMPLES=OFF -DBUILD_LIBCURL_DOCS=OFF -DBUILD_MISC_DOCS=OFF -DENABLE_CURL_MANUAL=OFF ^
 -DCURL_USE_MBEDTLS=ON -DCURL_USE_SCHANNEL=OFF -DCURL_USE_OPENSSL=OFF -DCURL_USE_LIBPSL=OFF -DCURL_USE_LIBSSH2=OFF -DUSE_LIBIDN2=OFF -DUSE_WIN32_IDN=OFF -DUSE_NGHTTP2=OFF -DCURL_ZLIB=OFF -DCURL_BROTLI=OFF -DCURL_ZSTD=OFF ^
 -DHTTP_ONLY=ON -DCURL_DISABLE_LDAP=ON -DCURL_DISABLE_NTLM=ON -DCURL_DISABLE_KERBEROS_AUTH=ON -DCURL_DISABLE_NEGOTIATE_AUTH=ON -DCURL_DISABLE_AWS=ON -DENABLE_UNICODE=ON ^
 -DCMAKE_POLICY_DEFAULT_CMP0091=NEW -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL || exit /b 1
cmake --build build\third_party\curl-x64-build || exit /b 1
cmake --install build\third_party\curl-x64-build || exit /b 1
