cmake_minimum_required(VERSION 4.0)
project(labs_pure_gpu_spine38 LANGUAGES CXX)
include("${CMAKE_CURRENT_LIST_DIR}/../msvc-parallel.cmake")
if(NOT WIN32)
    return()
endif()
set(root "${CMAKE_CURRENT_SOURCE_DIR}/../..")
if(NOT TARGET spine)
    set(CMAKE_CXX_STANDARD 20)
    add_subdirectory("${root}/spine-runtimes-cpp-38" spine)
endif()
set(assets "${CMAKE_CURRENT_BINARY_DIR}/assets")
enable_language(RC)
set_property(SOURCE resources/spine.rc PROPERTY OBJECT_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/spine.hlsl"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/menu.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/spineboy-pro.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/raptor-pro.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/raptor.atlas"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/raptor.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/spineboy-ess.json"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/spineboy.atlas"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/spineboy.png")
add_custom_command(OUTPUT "${assets}/walk.h"
    COMMAND "${CMAKE_COMMAND}" "-Ddir=${assets}" -P "${CMAKE_CURRENT_SOURCE_DIR}/assets.cmake"
    DEPENDS assets.cmake resources/spineboy-ess.json resources/spineboy-pro.json resources/raptor-pro.json
    ${XX11_NINJA_JOB_POOL_ARGS}
    VERBATIM)
add_executable(${PROJECT_NAME} EXCLUDE_FROM_ALL main.cpp menu.h resources/spine.rc "${assets}/walk.h")
target_include_directories(${PROJECT_NAME} PRIVATE "${assets}" "${root}/stb"
    "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/resources")
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_20)
target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(${PROJECT_NAME} PRIVATE spine d3d12 dxgi d3dcompiler)

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/utf-8>")
endif()

lab_reuse_pch(${PROJECT_NAME} "")
