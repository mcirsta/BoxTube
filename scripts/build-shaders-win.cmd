@echo off
rem Usage: vsenv.cmd x64 scripts\build-shaders-win.cmd
rem Builds shaderc v2026.5 (with the glslang, SPIRV-Tools and SPIRV-Headers revisions its DEPS pins) and SPIRV-Cross
rem vulkan-sdk-1.4.363.0 as static libraries into build\third_party\shaders-x64. mpv needs them for its Direct3D 11 renderer.
set P=%CD%\build\third_party\shaders-x64
set COMMON=-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_C_COMPILER=clang-cl -DCMAKE_CXX_COMPILER=clang-cl -DCMAKE_INSTALL_PREFIX=%P% -DCMAKE_MSVC_RUNTIME_LIBRARY=MultiThreadedDLL
cmake -S third_party\shaderc-2026.5 -B build\third_party\shaderc-build %COMMON% -DSHADERC_SKIP_TESTS=ON -DSHADERC_SKIP_EXAMPLES=ON -DSHADERC_SKIP_COPYRIGHT_CHECK=ON -DSHADERC_ENABLE_SHARED_CRT=ON -DSPIRV_SKIP_EXECUTABLES=ON -DSPIRV_SKIP_TESTS=ON -DSPIRV_WERROR=OFF -DENABLE_GLSLANG_BINARIES=OFF -DGLSLANG_TESTS=OFF -DBUILD_TESTING=OFF || exit /b 1
cmake --build build\third_party\shaderc-build --target install || exit /b 1
cmake -S third_party\SPIRV-Cross-1.4.363 -B build\third_party\spirv-cross-build %COMMON% -DSPIRV_CROSS_SHARED=OFF -DSPIRV_CROSS_STATIC=ON -DSPIRV_CROSS_CLI=OFF -DSPIRV_CROSS_ENABLE_TESTS=OFF -DSPIRV_CROSS_ENABLE_MSL=OFF -DSPIRV_CROSS_ENABLE_CPP=OFF -DSPIRV_CROSS_ENABLE_REFLECT=OFF -DSPIRV_CROSS_ENABLE_UTIL=OFF || exit /b 1
cmake --build build\third_party\spirv-cross-build --target install || exit /b 1
