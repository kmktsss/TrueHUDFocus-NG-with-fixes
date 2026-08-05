cmake_minimum_required(VERSION 3.21)
project(TrueHUDFocus VERSION 1.0.0 LANGUAGES CXX)

set(BUILD_TESTS OFF CACHE BOOL "" FORCE)
add_subdirectory(lib/commonlibsse-ng commonlib)

# A plain source add_subdirectory does NOT define add_commonlibsse_plugin
if(NOT COMMAND add_commonlibsse_plugin)
    include(lib/commonlibsse-ng/cmake/CommonLibSSE.cmake)
endif()

add_commonlibsse_plugin(${PROJECT_NAME}
    AUTHOR "smacked2k"
    SOURCES src/plugin.cpp src/Settings.cpp)
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
target_compile_options(${PROJECT_NAME} PRIVATE /Zc:preprocessor /permissive- /EHsc /MP -DWIN32_LEAN_AND_MEAN -DNOMINMAX -DUNICODE -D_UNICODE)
target_precompile_headers(${PROJECT_NAME} PRIVATE src/PCH.h)
