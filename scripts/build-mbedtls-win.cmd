@echo off
rem Usage: vsenv.cmd x64 scripts\build-mbedtls-win.cmd   Builds mbedTLS (static, release) into build\third_party\mbedtls-x64.
rem Threading on (core/mbedtls/threading_alt.h): mbedTLS, curl and the core must agree. CFLAGS is read on the first configure only.
if exist build\third_party\mbedtls-x64-build\CMakeCache.txt findstr /c:"MBEDTLS_THREADING_ALT" build\third_party\mbedtls-x64-build\CMakeCache.txt >nul || rmdir /s /q build\third_party\mbedtls-x64-build 2>nul
set CFLAGS=/DMBEDTLS_THREADING_C /DMBEDTLS_THREADING_ALT /I%CD%\core\mbedtls
cmake -S third_party\mbedtls-4.3.0 -B build\third_party\mbedtls-x64-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=%CD%\build\third_party\mbedtls-x64 -DENABLE_PROGRAMS=OFF -DENABLE_TESTING=OFF -DUSE_STATIC_MBEDTLS_LIBRARY=ON -DUSE_SHARED_MBEDTLS_LIBRARY=OFF -DMBEDTLS_FATAL_WARNINGS=OFF -DCMAKE_POLICY_DEFAULT_CMP0091=NEW -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL || exit /b 1
cmake --build build\third_party\mbedtls-x64-build || exit /b 1
cmake --install build\third_party\mbedtls-x64-build || exit /b 1
