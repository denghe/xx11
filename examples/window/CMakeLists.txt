cmake_minimum_required(VERSION 4.0)

# Default to release build if not specified
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the type of build, options are: Debug Release RelWithDebInfo MinSizeRel." FORCE)
endif()

set(name examples_window)
project(${name})

file(GLOB sources CONFIGURE_DEPENDS
	src/*.cpp
	src/*.c
	src/*.h
	src/*.hpp
	src/*.inc
	tp_base/*.h
	tp_base/*.cpp
	tp_res/*.h
	tp_res/*.cpp
	#... more tp_xxx/*.h *.cpp here
)

add_executable(${name} ${sources})
target_sources(${name} PRIVATE ../../ufbx/ufbx.c)
# Windowed startup: no console window; press Ctrl+Shift+Tab in the app for the in-game console.
if(WIN32)
	set_target_properties(${name} PROPERTIES WIN32_EXECUTABLE TRUE)
endif()
target_include_directories(${name} PRIVATE
	"${CMAKE_CURRENT_SOURCE_DIR}/src"
	"${CMAKE_CURRENT_SOURCE_DIR}/tp_base"
	"${CMAKE_CURRENT_SOURCE_DIR}/tp_res"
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
include(../../cmake/xx11-example-options.cmake)
target_link_libraries(${name} PRIVATE xx DirectXMath)

target_precompile_headers(${name}
	PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/src/pch.h>
)

xx_configure_example(${name})

option(XX_BUILD_FBX_REGRESSION "Build GPU FBX capture and numerical regression tools" OFF)
if(XX_BUILD_FBX_REGRESSION)
	add_executable(fbx_math_regression
		../../tests/window/fbx_math_regression.cpp
		src/fbx_gpu_frame_baker.cpp
		../../ufbx/ufbx.c
	)
	# The numerical tool includes the baker implementation once to test private
	# helpers against the frozen scalar reference without expanding its public API.
	add_executable(fbx_math_numeric
		../../tests/window/fbx_math_numeric.cpp
		../../ufbx/ufbx.c
	)
	foreach(fbx_test_target IN ITEMS fbx_math_regression fbx_math_numeric)
		target_include_directories(${fbx_test_target} PRIVATE
			"${CMAKE_CURRENT_SOURCE_DIR}/src"
			"${CMAKE_CURRENT_SOURCE_DIR}/../.."
		)
		target_link_libraries(${fbx_test_target} PRIVATE xx DirectXMath)
		if(MSVC)
			target_compile_options(${fbx_test_target} PRIVATE /utf-8 /bigobj /fp:fast)
			target_compile_definitions(${fbx_test_target} PRIVATE
				$<$<NOT:$<CONFIG:Debug>>:_SECURE_SCL=0>
				$<$<NOT:$<CONFIG:Debug>>:_HAS_ITERATOR_DEBUGGING=0>
			)
			target_link_options(${fbx_test_target} PRIVATE
				$<$<CONFIG:Debug>:/NODEFAULTLIB:libcmtd.lib>
				$<$<NOT:$<CONFIG:Debug>>:/NODEFAULTLIB:libcmt.lib>
			)
		endif()
		xx_configure_example(${fbx_test_target})
	endforeach()
endif()
