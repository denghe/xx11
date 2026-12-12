cmake_minimum_required(VERSION 3.24)
project(phys_motion_tests LANGUAGES CXX)

enable_testing()
add_executable(snake_motion_smoke snake_motion_smoke.cpp ../../src/xx_curvemovepath.cpp)
target_include_directories(snake_motion_smoke PRIVATE ../../include)
target_compile_features(snake_motion_smoke PRIVATE cxx_std_23)
set_target_properties(snake_motion_smoke PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(snake_motion_smoke PRIVATE /W4 /EHsc /utf-8 /Zc:preprocessor /fp:fast)
else()
    target_compile_options(snake_motion_smoke PRIVATE -Wall -Wextra -Wpedantic)
endif()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME snake_motion
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/run_silent.py"
        --exe "$<TARGET_FILE:snake_motion_smoke>"
        --log "${CMAKE_CURRENT_BINARY_DIR}/snake-motion.log"
        --timeout 60 -- motion-test
)
