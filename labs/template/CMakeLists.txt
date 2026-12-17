cmake_minimum_required(VERSION 4.0)

# Copy this folder under labs and rename it. CMake automatically discovers labs_<folder>.
get_filename_component(lab_name "${CMAKE_CURRENT_SOURCE_DIR}" NAME)
project(labs_${lab_name} LANGUAGES CXX)
include("${CMAKE_CURRENT_LIST_DIR}/../msvc-parallel.cmake")

add_executable(${PROJECT_NAME} src/main.cpp)
target_compile_features(${PROJECT_NAME} PRIVATE cxx_std_23)
set_target_properties(${PROJECT_NAME} PROPERTIES
	CXX_EXTENSIONS OFF
	CXX_SCAN_FOR_MODULES OFF
)

if(MSVC)
	target_compile_options(${PROJECT_NAME} PRIVATE /utf-8 /Zc:preprocessor)
endif()

lab_reuse_pch(${PROJECT_NAME} "src/")
