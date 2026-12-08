cmake_minimum_required(VERSION 4.0)

# Default to release build if not specified
if(NOT CMAKE_BUILD_TYPE)
	set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the type of build, options are: Debug Release RelWithDebInfo MinSizeRel." FORCE)
endif()

set(name examples_window)
project(${name})

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)

include_directories(
	src/
	tp_base/
	tp_res/
	#... more tp_xxx/ here
)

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
target_include_directories(${name} PRIVATE ../..)

source_group("" FILES ${sources})
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${sources})

add_subdirectory(../../ xx)
add_subdirectory(../../DirectXMath DirectXMath)
target_link_libraries(${name} xx DirectXMath)

target_precompile_headers(${name}
	PRIVATE $<$<COMPILE_LANGUAGE:CXX>:${CMAKE_CURRENT_SOURCE_DIR}/src/pch.h>
)

if(MSVC)

	# target_link_options(${name} PRIVATE "/SUBSYSTEM:WINDOWS")
	add_compile_definitions(UNICODE _UNICODE)
	add_compile_options("/utf-8")

	target_link_options(${name} PRIVATE
		$<$<CONFIG:MinSizeRel>:/LTCG>
		$<$<CONFIG:Release>:/LTCG>
		$<$<CONFIG:RelWithDebInfo>:/LTCG>
	)

	target_compile_options(${name} PRIVATE
		"$<$<CONFIG:MinSizeRel>:/GL>"
		"$<$<CONFIG:Release>:/GL>"
		"$<$<CONFIG:RelWithDebInfo>:/GL>"
	)

	target_link_options(${name} PRIVATE
		$<$<CONFIG:Debug>:/NODEFAULTLIB:libcmtd.lib>
		$<$<CONFIG:MinSizeRel>:/NODEFAULTLIB:libcmt.lib>
		$<$<CONFIG:Release>:/NODEFAULTLIB:libcmt.lib>
		$<$<CONFIG:RelWithDebInfo>:/NODEFAULTLIB:libcmt.lib>
	)
	
	target_compile_definitions(${name} PRIVATE
		"$<$<CONFIG:MinSizeRel>:_SECURE_SCL=0>"
		"$<$<CONFIG:MinSizeRel>:_HAS_ITERATOR_DEBUGGING=0>"
		"$<$<CONFIG:Release>:_SECURE_SCL=0>"
		"$<$<CONFIG:Release>:_HAS_ITERATOR_DEBUGGING=0>"
		"$<$<CONFIG:RelWithDebInfo>:_SECURE_SCL=0>"
		"$<$<CONFIG:RelWithDebInfo>:_HAS_ITERATOR_DEBUGGING=0>"
	)

	add_compile_options($<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>)
	target_compile_options(${name} PRIVATE
		$<$<PLATFORM_ID:Windows>:/fp:fast>
		$<$<COMPILE_LANGUAGE:C>:/std:c17>
		$<$<PLATFORM_ID:Windows>:/bigobj>
		$<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>
	)

	set_target_properties(${name} PROPERTIES VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

	#target_compile_options(${name} PRIVATE $<$<PLATFORM_ID:Windows>:/arch:AVX2>)

else()

	target_compile_options(${name} PRIVATE -Wno-invalid-offsetof)

endif()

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
		target_include_directories(${fbx_test_target} PRIVATE src ../..)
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
	endforeach()
endif()
