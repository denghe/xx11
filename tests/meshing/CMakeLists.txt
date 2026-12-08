cmake_minimum_required(VERSION 3.24)
project(meshing_cpu_tests LANGUAGES CXX)

enable_testing()
set(MESHING_SOURCE_DIR "${CMAKE_CURRENT_LIST_DIR}/../../examples/meshing/src")
add_executable(meshing_cpu_tests
    meshing_tests.cpp
    "${MESHING_SOURCE_DIR}/voxel_chunk.cpp"
    "${MESHING_SOURCE_DIR}/voxel_map.cpp"
    "${MESHING_SOURCE_DIR}/voxel_mesher.cpp"
)
target_include_directories(meshing_cpu_tests PRIVATE "${MESHING_SOURCE_DIR}")
target_compile_features(meshing_cpu_tests PRIVATE cxx_std_23)
if(MSVC)
    target_compile_options(meshing_cpu_tests PRIVATE /W4 /utf-8)
else()
    target_compile_options(meshing_cpu_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME meshing_cpu COMMAND meshing_cpu_tests)

add_executable(meshing_cpu_benchmark
    meshing_benchmark.cpp
    "${MESHING_SOURCE_DIR}/voxel_chunk.cpp"
    "${MESHING_SOURCE_DIR}/voxel_map.cpp"
    "${MESHING_SOURCE_DIR}/voxel_mesher.cpp"
)
target_include_directories(meshing_cpu_benchmark PRIVATE "${MESHING_SOURCE_DIR}")
target_compile_features(meshing_cpu_benchmark PRIVATE cxx_std_23)
if(MSVC)
    target_compile_options(meshing_cpu_benchmark PRIVATE /W4 /utf-8)
endif()
