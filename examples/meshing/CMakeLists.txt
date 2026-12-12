cmake_minimum_required(VERSION 4.0)

# Default to release build if not specified
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the type of build, options are: Debug Release RelWithDebInfo MinSizeRel." FORCE)
endif()

set(name examples_meshing)
project(${name})

file(GLOB sources CONFIGURE_DEPENDS
	src/*.cpp
	src/*.c
	src/*.h
	src/*.hpp
	src/*.inc
	tp_base/*.h
	tp_base/*.cpp
	#... more tp_xxx/*.h *.cpp here
)

add_executable(${name} ${sources})
# Windowed startup: no console window; press Ctrl+Shift+Tab in the app for the in-game console.
if(WIN32)
	set_target_properties(${name} PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
target_include_directories(${name} PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}/src"
	"${CMAKE_CURRENT_SOURCE_DIR}/tp_base"
	"${CMAKE_CURRENT_SOURCE_DIR}/../.."
)

source_group("" FILES ${sources})
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${sources})

if(NOT TARGET xx)
	set(XX_BUILD_EXAMPLES OFF)
	add_subdirectory(../.. xx)
endif()
if(NOT TARGET DirectXMath)
	add_subdirectory(../../DirectXMath DirectXMath)
endif()
target_link_libraries(${name} PRIVATE xx DirectXMath)
include(../../cmake/xx11-example-options.cmake)

target_precompile_headers(${name}
	PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/src/pch.h>
)

# Keep the CPU mesher independent of the window/render headers and usable in tests.
set_source_files_properties(
	src/voxel_chunk.cpp src/voxel_map.cpp src/voxel_mesher.cpp src/voxel_mesh_tasks.cpp
	PROPERTIES SKIP_PRECOMPILE_HEADERS ON
)

# The executable can also be launched directly from its build directory.
add_custom_command(TARGET ${name} POST_BUILD
	COMMAND ${CMAKE_COMMAND} -E copy_directory
		"${CMAKE_CURRENT_SOURCE_DIR}/res" "$<TARGET_FILE_DIR:${name}>/res"
)

xx_configure_example(${name})
