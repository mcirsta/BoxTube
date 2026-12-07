# Static ICU4C (common + i18n) for linking into JavaScriptCore, built with clang-cl from the official
# source release. Data is NOT built here: see build-icu-static.cmd (filtered .dat -> icudt.lib).
cmake_minimum_required(VERSION 3.20)
project(icu_static CXX)
set(ICU_SOURCE "" CACHE PATH "path to icu/source")
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_MSVC_RUNTIME_LIBRARY MultiThreadedDLL)
file(GLOB UC_SRC ${ICU_SOURCE}/common/*.cpp)
file(GLOB IN_SRC ${ICU_SOURCE}/i18n/*.cpp)
add_compile_definitions(U_STATIC_IMPLEMENTATION WIN32 _CRT_SECURE_NO_DEPRECATE U_ATTRIBUTE_DEPRECATED=
    $<$<CONFIG:Release>:NDEBUG>)
add_compile_options(/utf-8 /EHsc /GR /Zc:wchar_t /Gy /Gw -Wno-everything)
add_library(icuuc STATIC ${UC_SRC})
target_compile_definitions(icuuc PRIVATE U_COMMON_IMPLEMENTATION)
target_include_directories(icuuc PRIVATE ${ICU_SOURCE}/common)
add_library(icuin STATIC ${IN_SRC})
target_compile_definitions(icuin PRIVATE U_I18N_IMPLEMENTATION)
target_include_directories(icuin PRIVATE ${ICU_SOURCE}/common ${ICU_SOURCE}/i18n)
