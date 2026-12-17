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
set(common "${CMAKE_CURRENT_SOURCE_DIR}/../gpu_spine38")
include("${common}/shaders.cmake")
set(source "${common}/spine.hlsl")
spine_shader(500 "${source}" Animate cs)
spine_shader(501 "${source}" VS vs)
spine_shader(502 "${source}" PS ps)
spine_shader(503 "${source}" Probe cs)
spine_shader(504 "${source}" Animate cs -DQUEUE=1 -DQUEUE_COMPUTE=1)
spine_shader(505 "${source}" VS vs -DQUEUE=1 -DQUEUE_RENDER=1)
spine_shader(506 "${source}" Probe cs -DQUEUE=1 -DQUEUE_RENDER=1)
spine_shader(507 "${source}" Animate cs -DQUEUE=1 -DQUEUE_COMPUTE=1 -DEVENT_PASS=1)
spine_runtime(${PROJECT_NAME})

if(MSVC)
    target_compile_options(${PROJECT_NAME} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/utf-8>")
endif()

lab_reuse_pch(${PROJECT_NAME} "")
