@echo off
rem Usage: vsenv.cmd x64 scripts\build-mbedtls-win.cmd   Builds mbedTLS (static, release) into build\third_party\mbedtls-x64.
cmake -S third_party\mbedtls-4.3.0 -B build\third_party\mbedtls-x64-build -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=%CD%\build\third_party\mbedtls-x64 -DENABLE_PROGRAMS=OFF -DENABLE_TESTING=OFF -DUSE_STATIC_MBEDTLS_LIBRARY=ON -DUSE_SHARED_MBEDTLS_LIBRARY=OFF -DMBEDTLS_FATAL_WARNINGS=OFF -DCMAKE_POLICY_DEFAULT_CMP0091=NEW -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL || exit /b 1
cmake --build build\third_party\mbedtls-x64-build || exit /b 1
cmake --install build\third_party\mbedtls-x64-build || exit /b 1
