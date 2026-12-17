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
find_package(Python3 3.8 REQUIRED COMPONENTS Interpreter)
set(rigs resources/spineboy-ess.json resources/spineboy-pro.json resources/raptor-pro.json)
# Fixture indices follow the resource IDs in spine.rc.
foreach(model alien-pro owl-pro stretchyman-pro constraint-cases vine-pro tank-pro mix-and-match-pro path-cases)
    list(APPEND rigs "resources/checks/${model}.json")
endforeach()
list(TRANSFORM rigs PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
set(tracks "${assets}/tracks.bin")
add_custom_command(OUTPUT "${tracks}"
    COMMAND Python3::Interpreter "${CMAKE_CURRENT_SOURCE_DIR}/pack_tracks.py" "${tracks}" ${rigs}
    DEPENDS pack_tracks.py ${rigs}
    ${XX11_NINJA_JOB_POOL_ARGS}
    VERBATIM)
file(GLOB check_files CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/resources/checks/*.atlas"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/checks/*.png")
set_property(SOURCE resources/spine.rc PROPERTY OBJECT_DEPENDS
    ${check_files} ${rigs} "${tracks}"
    "${CMAKE_CURRENT_SOURCE_DIR}/spine.hlsl"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/menu.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/raptor.atlas"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/raptor.png"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/spineboy.atlas"
    "${CMAKE_CURRENT_SOURCE_DIR}/resources/spineboy.png")
add_executable(${PROJECT_NAME} EXCLUDE_FROM_ALL main.cpp menu.h stb.cpp resources/spine.rc)
add_custom_target(${PROJECT_NAME}_tracks DEPENDS "${tracks}")
add_dependencies(${PROJECT_NAME} ${PROJECT_NAME}_tracks)
target_include_directories(${PROJECT_NAME} PRIVATE "${assets}" "${root}/stb"
    "${CMAKE_CURRENT_SOURCE_DIR}" "${CMAKE_CURRENT_SOURCE_DIR}/resources")
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_20)
target_compile_definitions(${PROJECT_NAME} PRIVATE NOMINMAX WIN32_LEAN_AND_MEAN)
target_link_libraries(${PROJECT_NAME} PRIVATE spine d3d12 dxgi d3dcompiler)

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/utf-8>")
endif()

lab_reuse_pch(${PROJECT_NAME} "")
