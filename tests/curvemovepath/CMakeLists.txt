cmake_minimum_required(VERSION 3.24)
project(curvemovepath_tests LANGUAGES CXX)

add_executable(curvemovepath_tests
    curvemovepath_tests.cpp
    ../../src/xx_curvemovepath.cpp
)
target_include_directories(curvemovepath_tests PRIVATE ../../include)
target_compile_features(curvemovepath_tests PRIVATE cxx_std_23)
set_target_properties(curvemovepath_tests PROPERTIES CXX_EXTENSIONS OFF)
if(MSVC)
    target_compile_options(curvemovepath_tests PRIVATE /W4 /EHsc /utf-8 /Zc:preprocessor)
endif()

# Run this EXE through tests/phys/run_silent.py, including when invoked by CTest.
find_package(Python3 REQUIRED COMPONENTS Interpreter)
enable_testing()
add_test(NAME curvemovepath
    COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/../phys/run_silent.py"
        --exe "$<TARGET_FILE:curvemovepath_tests>"
        --log "${CMAKE_CURRENT_BINARY_DIR}/curvemovepath-tests.log"
        --timeout 20 -- --tests
)
