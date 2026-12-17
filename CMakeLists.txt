cmake_minimum_required(VERSION 4.0)

project(xx11 LANGUAGES C CXX)

include(cmake/xx11-ninja-jobs.cmake)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_CXX_SCAN_FOR_MODULES OFF)
# 供 tests/standalone-compile 读取真实编译参数（cl.exe 路径、include 目录、宏）
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(XX_BUILD_EXAMPLES "Build all example applications" ${PROJECT_IS_TOP_LEVEL})
option(XX_BUILD_LABS "Build standalone lab projects" ${PROJECT_IS_TOP_LEVEL})

#set(XX_DX_VERSION "12" CACHE STRING "Direct3D backend (11 or 12)" FORCE)
#set(XX_DX_VERSION "11" CACHE STRING "Direct3D backend (11 or 12)" FORCE)
set(XX_DX_VERSION "12" CACHE STRING "Direct3D backend (11 or 12)")

set_property(CACHE XX_DX_VERSION PROPERTY STRINGS 11 12)
if(NOT XX_DX_VERSION MATCHES "^(11|12)$")
	message(FATAL_ERROR "XX_DX_VERSION must be 11 or 12, got '${XX_DX_VERSION}'")
endif()
SET(BUILD_TESTING OFF CACHE BOOL "BUILD_TESTING" FORCE)
SET(USE_MSVC_RUNTIME_LIBRARY_DLL OFF CACHE BOOL "USE_MSVC_RUNTIME_LIBRARY_DLL" FORCE)
SET(ZSTD_BUILD_PROGRAMS OFF CACHE BOOL "ZSTD_BUILD_PROGRAMS" FORCE)
SET(ZSTD_BUILD_SHARED OFF CACHE BOOL "ZSTD_BUILD_SHARED" FORCE)
SET(ZSTD_BUILD_TESTS OFF CACHE BOOL "ZSTD_BUILD_SHARED" FORCE)
SET(ZSTD_LEGACY_SUPPORT OFF CACHE BOOL "ZSTD_LEGACY_SUPPORT" FORCE)
SET(ZSTD_MULTITHREAD_SUPPORT_DEFAULT OFF CACHE BOOL "ZSTD_MULTITHREAD_SUPPORT_DEFAULT" FORCE)
SET(ZSTD_MULTITHREAD_SUPPORT OFF CACHE BOOL "ZSTD_MULTITHREAD_SUPPORT" FORCE)
add_subdirectory(zstd/build/cmake zstd)

#SET(BOX2D_AVX2 ON CACHE BOOL "BOX2D_AVX2" FORCE)
add_subdirectory(box2d box2d)

SET(ENKITS_BUILD_C_INTERFACE OFF CACHE BOOL "ENKITS_BUILD_C_INTERFACE" FORCE)
SET(ENKITS_BUILD_EXAMPLES OFF CACHE BOOL "ENKITS_BUILD_EXAMPLES" FORCE)
add_subdirectory(enkiTS enkiTS)

add_subdirectory(lmdb lmdb)

add_subdirectory(spine-runtimes-cpp-38 spine)

add_subdirectory(soloud soloud)

add_subdirectory(ogg ogg)

SET(OPUS_STATIC_RUNTIME ON CACHE BOOL "OPUS_STATIC_RUNTIME" FORCE)
add_subdirectory(opus opus)

SET(OP_DISABLE_DOCS ON CACHE BOOL "OP_DISABLE_DOCS" FORCE)
SET(OP_DISABLE_EXAMPLES ON CACHE BOOL "OP_DISABLE_EXAMPLES" FORCE)
SET(OP_DISABLE_HTTP ON CACHE BOOL "OP_DISABLE_HTTP" FORCE)
add_subdirectory(opusfile opusfile)

option(XX_UNITY_BUILD "Compile the engine as a single translation unit (src/xx.cpp)" ON)
option(XX_DEV_FAST "Skip /GL and /LTCG for faster development links" ON)

file(GLOB xx_support CONFIGURE_DEPENDS
	include/*.h
	include/*.natvis
	deps/*.h
	deps/*.cpp
	stb/*.h
)

# xx.cpp merges every engine .cpp into one translation unit. With the option OFF the
# same sources are grouped into six layered units (see docs/tu-split-plan.md); each
# tu_*.cpp includes the .cpp files of its layer, so they are never compiled twice.
if (XX_UNITY_BUILD)
	set(xx_engine_sources src/xx.cpp)
else()
	set(xx_engine_sources
		src/tu_core.cpp
		src/tu_platform.cpp
		src/tu_render.cpp
		src/tu_audio.cpp
		src/tu_ui.cpp
		src/tu_framework.cpp
	)
endif()

set(xx_sources ${xx_support} ${xx_engine_sources})
add_library(xx
    ${xx_sources}
)
target_compile_features(xx PRIVATE cxx_std_23)
# The backend changes public types, including GLTexture and Shader.
target_compile_definitions(xx PUBLIC XX_DX_VERSION=${XX_DX_VERSION})
set_target_properties(xx PROPERTIES
	CXX_EXTENSIONS OFF
	CXX_SCAN_FOR_MODULES OFF
)

if (WIN32)
	target_link_libraries(xx PRIVATE winmm d3d${XX_DX_VERSION} dxgi d3dcompiler user32 gdi32 imm32 shell32)
endif()

option(XX_ENABLE_MODERN_QUAD "Build the SM 6.6 DX12 Quad renderer (requires DXC)" OFF)
if(XX_ENABLE_MODERN_QUAD)
	if(NOT WIN32 OR NOT XX_DX_VERSION STREQUAL "12")
		message(FATAL_ERROR "XX_ENABLE_MODERN_QUAD requires the Windows DX12 backend")
	endif()
	include(cmake/modern-quad.cmake)
endif()

source_group("" FILES ${xx_sources})
source_group(TREE ${CMAKE_CURRENT_SOURCE_DIR} FILES ${xx_sources})

target_include_directories(xx PUBLIC
	"${CMAKE_CURRENT_SOURCE_DIR}/include"
	"${CMAKE_CURRENT_SOURCE_DIR}/deps"
	"${CMAKE_CURRENT_SOURCE_DIR}/stb"
)
target_link_libraries(xx PUBLIC
	libzstd_static lmdb spine box2d enkiTS soloud ogg opus opusfile
)
if (APPLE)
	#target_sources(xx PRIVATE src/xx_ime_mac.cpp)
	find_library(AUDIOTOOLBOX_FRAMEWORK AudioToolbox)
	find_library(CARBON_FRAMEWORK Carbon)
	target_link_libraries(xx PRIVATE ${AUDIOTOOLBOX_FRAMEWORK} ${CARBON_FRAMEWORK})
endif()


if(MSVC)

	target_compile_definitions(xx PUBLIC UNICODE _UNICODE)
	target_compile_options(xx PUBLIC /utf-8)

	if(NOT XX_DEV_FAST)
		target_link_options(xx PRIVATE
			$<$<CONFIG:MinSizeRel>:/LTCG>
			$<$<CONFIG:Release>:/LTCG>
			$<$<CONFIG:RelWithDebInfo>:/LTCG>
		)

		target_compile_options(xx PRIVATE
			"$<$<CONFIG:MinSizeRel>:/GL>"
			"$<$<CONFIG:Release>:/GL>"
			"$<$<CONFIG:RelWithDebInfo>:/GL>"
		)
	endif()

	target_link_options(xx PRIVATE
		$<$<CONFIG:Debug>:/NODEFAULTLIB:libcmtd.lib>
		$<$<CONFIG:MinSizeRel>:/NODEFAULTLIB:libcmt.lib>
		$<$<CONFIG:Release>:/NODEFAULTLIB:libcmt.lib>
		$<$<CONFIG:RelWithDebInfo>:/NODEFAULTLIB:libcmt.lib>
	)
	
	target_compile_definitions(xx PRIVATE
		"$<$<CONFIG:MinSizeRel>:_SECURE_SCL=0>"
		"$<$<CONFIG:MinSizeRel>:_HAS_ITERATOR_DEBUGGING=0>"
		"$<$<CONFIG:Release>:_SECURE_SCL=0>"
		"$<$<CONFIG:Release>:_HAS_ITERATOR_DEBUGGING=0>"
		"$<$<CONFIG:RelWithDebInfo>:_SECURE_SCL=0>"
		"$<$<CONFIG:RelWithDebInfo>:_HAS_ITERATOR_DEBUGGING=0>"
	)

	#add_compile_options($<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>)
	target_compile_options(xx PRIVATE
		$<$<PLATFORM_ID:Windows>:/fp:fast>
		$<$<COMPILE_LANGUAGE:C>:/std:c17>
		$<$<PLATFORM_ID:Windows>:/bigobj>
		$<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>
	)

	target_compile_options(xx PUBLIC
		$<$<PLATFORM_ID:Windows>:/Zc:preprocessor>
	)
	
	target_compile_options(libzstd_static PRIVATE $<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>)
	target_compile_options(lmdb PRIVATE $<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>)
	target_compile_options(spine PRIVATE $<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>)
	target_compile_options(box2d PRIVATE $<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>)
	target_compile_options(enkiTS PRIVATE $<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>)
	target_compile_options(soloud PRIVATE $<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>)
	target_compile_options(ogg PRIVATE $<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>)
	target_compile_options(opus PRIVATE $<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>)
	target_compile_options(opusfile PRIVATE $<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>)
	target_compile_options(opusurl PRIVATE $<$<PLATFORM_ID:Windows>:/MP${Biogears_BUILD_PARALLEL_LEVEL}>)
	
	#target_compile_options(xx PRIVATE $<$<PLATFORM_ID:Windows>:/arch:AVX2>)
	
else()
	
	target_compile_options(xx PRIVATE -Wno-invalid-offsetof)

endif()

if(XX_BUILD_EXAMPLES AND CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
	add_subdirectory(DirectXMath DirectXMath)
	include(cmake/xx11-example-options.cmake)
	if(XX_DX_VERSION STREQUAL "12")
		add_executable(dx12_quad_benchmark EXCLUDE_FROM_ALL tests/window/dx12_quad_benchmark.cpp)
		target_link_libraries(dx12_quad_benchmark PRIVATE xx)
		xx_configure_example(dx12_quad_benchmark)
		if(XX_ENABLE_MODERN_QUAD)
			add_executable(dx12_modern_quad_benchmark EXCLUDE_FROM_ALL tests/window/dx12_modern_quad_benchmark.cpp)
			target_link_libraries(dx12_modern_quad_benchmark PRIVATE xx)
			xx_configure_example(dx12_modern_quad_benchmark)
		endif()
	endif()
	add_subdirectory(examples/window)
	add_subdirectory(examples/meshing)
	add_subdirectory(examples/phys)
	add_subdirectory(examples/joypad)
	add_subdirectory(examples/phys2)
endif()

if(XX_BUILD_LABS AND PROJECT_IS_TOP_LEVEL)
	file(GLOB lab_projects CONFIGURE_DEPENDS LIST_DIRECTORIES false "labs/*/CMakeLists.txt")
	foreach(lab_project IN LISTS lab_projects)
		get_filename_component(lab_dir "${lab_project}" DIRECTORY)
		add_subdirectory("${lab_dir}")
	endforeach()
endif()
