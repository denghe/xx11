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

# Exercise the real worker scheduler without linking the graphics/window library.
set(ENKITS_BUILD_C_INTERFACE OFF CACHE BOOL "Build C interface" FORCE)
set(ENKITS_BUILD_EXAMPLES OFF CACHE BOOL "Build example applications" FORCE)
add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../../enkiTS" enkiTS)
add_executable(meshing_async_tests
    meshing_async_tests.cpp
    "${MESHING_SOURCE_DIR}/voxel_chunk.cpp"
    "${MESHING_SOURCE_DIR}/voxel_map.cpp"
    "${MESHING_SOURCE_DIR}/voxel_mesher.cpp"
    "${MESHING_SOURCE_DIR}/voxel_mesh_tasks.cpp"
)
target_include_directories(meshing_async_tests PRIVATE "${MESHING_SOURCE_DIR}")
target_compile_features(meshing_async_tests PRIVATE cxx_std_23)
target_link_libraries(meshing_async_tests PRIVATE enkiTS)
if(MSVC)
    target_compile_options(meshing_async_tests PRIVATE /W4 /utf-8)
else()
    target_compile_options(meshing_async_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME meshing_async COMMAND meshing_async_tests)
set_tests_properties(meshing_async PROPERTIES TIMEOUT 60)

# Camera math and conservative clip tests need no window or D3D device.
add_subdirectory("${CMAKE_CURRENT_LIST_DIR}/../../DirectXMath" DirectXMath)
add_executable(meshing_camera_tests meshing_camera_tests.cpp)
target_include_directories(meshing_camera_tests PRIVATE "${MESHING_SOURCE_DIR}")
target_compile_features(meshing_camera_tests PRIVATE cxx_std_23)
target_link_libraries(meshing_camera_tests PRIVATE DirectXMath)
if(MSVC)
    target_compile_options(meshing_camera_tests PRIVATE /W4 /utf-8 /fp:fast)
else()
    target_compile_options(meshing_camera_tests PRIVATE -Wall -Wextra -Wpedantic)
endif()
add_test(NAME meshing_camera COMMAND meshing_camera_tests)
