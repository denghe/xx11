cmake_minimum_required(VERSION 4.0)

get_filename_component(lab_name "${CMAKE_CURRENT_SOURCE_DIR}" NAME)
project(labs_${lab_name} LANGUAGES CXX)
include("${CMAKE_CURRENT_LIST_DIR}/../msvc-parallel.cmake")

set(root "${CMAKE_CURRENT_SOURCE_DIR}/../..")
option(SNAKE_PCH "Precompile stable Windows and SDK headers for faster edits" ON)

if(WIN32)
	# Ninja builds in CLion may have no Visual Studio SDK version or DXC on PATH.
	# Search the installed Windows SDKs from newest to oldest in that case.
	cmake_host_system_information(RESULT kits_root QUERY WINDOWS_REGISTRY
		"HKLM/SOFTWARE/Microsoft/Windows Kits/Installed Roots" VALUE KitsRoot10)
	file(GLOB sdk_bins "${kits_root}/bin/10.*/x64" "$ENV{WindowsSdkDir}/bin/10.*/x64")
	list(SORT sdk_bins COMPARE NATURAL ORDER DESCENDING)
	find_program(SNAKE_DXC dxc HINTS
		"$ENV{WindowsSdkVerBinPath}/x64"
		"${kits_root}/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64"
		${sdk_bins})
endif()

if(NOT WIN32 OR NOT EXISTS "${SNAKE_DXC}")
	set(reason "${PROJECT_NAME} requires Windows and DXC for Shader Model 6.0. Set -DSNAKE_DXC=<path/to/dxc.exe> if needed.")
	if(PROJECT_IS_TOP_LEVEL)
		message(FATAL_ERROR "${reason}")
	endif()
	message(STATUS "Skipping ${PROJECT_NAME}. ${reason}")
	return()
endif()

option(SNAKE_RES_BASELINE "Build a benchmark with the original lab's shaders and game layout" OFF)
set(shaders "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
if(SNAKE_RES_BASELINE)
    set(shaders "${CMAKE_CURRENT_SOURCE_DIR}/../pure_gpu_snake/shaders")
    set(entry src/baseline.cpp)
else()
    set(entry src/fields.cpp src/atlas.cpp shaders/labels.h src/main.cpp src/window.h src/progress.h
        src/smoke.cpp src/smoke_window.cpp src/capture.cpp src/capture.h src/audio.cpp src/audio.h
        src/music.cpp src/music.h src/spine_grass.cpp src/spine_grass.h)
endif()
add_executable(${PROJECT_NAME} WIN32 ${entry} src/gpu.cpp src/gpu.h "${shaders}/game.h")
if(SNAKE_RES_BASELINE)
    set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "${PROJECT_NAME}_baseline")
else()
    enable_language(RC)
    if(NOT TARGET spine)
        add_subdirectory("${root}/spine-runtimes-cpp-38" spine EXCLUDE_FROM_ALL)
        target_compile_features(spine PRIVATE cxx_std_17)
    endif()
    set(common "${CMAKE_CURRENT_LIST_DIR}/../gpu_spine38")
    target_include_directories(${PROJECT_NAME} PRIVATE "${common}")
    target_link_libraries(${PROJECT_NAME} PRIVATE spine)
    include("${common}/binary.cmake")
    if(NOT TARGET lmdb)
        enable_language(C)
        add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../../lmdb" lmdb)
    endif()
    set(zstd_dir "${CMAKE_CURRENT_SOURCE_DIR}/../../zstd/lib")
    if(TARGET libzstd_static)
        set(decoder libzstd_static)
    else()
        # Standalone lab builds only need the decoder.
        set(decoder ${PROJECT_NAME}_zstd)
        file(GLOB decoder_sources CONFIGURE_DEPENDS "${zstd_dir}/common/*.c" "${zstd_dir}/decompress/*.c")
        add_library(${decoder} STATIC ${decoder_sources})
        target_compile_definitions(${decoder} PRIVATE ZSTD_DISABLE_ASM ZSTD_LEGACY_SUPPORT=0)
    endif()
    target_sources(${PROJECT_NAME} PRIVATE src/gamepads.cpp src/gamepads.h)
    target_link_libraries(${PROJECT_NAME} PRIVATE xaudio2 lmdb imm32 dwrite xinput dinput8 dxguid ${decoder})
    set(assets resources/sprites.png resources/materials.png resources/canvas.png
        resources/ui.png resources/font.png resources/snake.ico resources/gamecontrollerdb.txt.zst)
    foreach(plant grass_1 grass_2 grass_3 grass_4 flower_1 flower_2)
        foreach(ext atlas skel png)
            list(APPEND assets "resources/spines/${plant}.${ext}")
        endforeach()
    endforeach()
    target_sources(${PROJECT_NAME} PRIVATE resources/snake.rc resources/resource.h ${assets})
    target_include_directories(${PROJECT_NAME} PRIVATE resources)
    # Recompile and relink embedded resources whenever any asset changes.
    list(TRANSFORM assets PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/")
    set_property(SOURCE resources/snake.rc PROPERTY OBJECT_DEPENDS "${assets}")
endif()
# Show shader sources in the IDE. Only the DXC commands below compile them.
set(shader_files "${shaders}/simulate.hlsl" "${shaders}/render.hlsl" "${shaders}/font.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/grass.hlsl")
set_source_files_properties(${shader_files} PROPERTIES HEADER_FILE_ONLY TRUE)
target_sources(${PROJECT_NAME} PRIVATE ${shader_files})
target_link_libraries(${PROJECT_NAME} PRIVATE d3d12 dxgi user32 shell32
    d3d11 dwmapi windowsapp windowscodecs ole32 shlwapi)
# The PCH producer has no dependency on DXC outputs or game resources.
set(snake_targets ${PROJECT_NAME})
if(MSVC AND SNAKE_PCH AND NOT CMAKE_DISABLE_PRECOMPILE_HEADERS)
    set(pch_target ${PROJECT_NAME}_pch)
    add_library(${pch_target} OBJECT src/pch.cpp src/pch.h)
    list(APPEND snake_targets ${pch_target})
    target_precompile_headers(${pch_target} PRIVATE src/pch.h)
    target_precompile_headers(${PROJECT_NAME} REUSE_FROM ${pch_target})
endif()

if(MSVC)
    # Older CMake caches can include /W3. Keep the override local to this lab.
    string(REGEX REPLACE "(^|[ \t])[-/]W[0-4]([ \t]|$)" "\\1" CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS}")
endif()

# Keep the producer and consumer on the same language mode, definitions and flags.
foreach(snake_target IN LISTS snake_targets)
    target_compile_features(${snake_target} PRIVATE cxx_std_23)
    set_target_properties(${snake_target} PROPERTIES CXX_EXTENSIONS OFF CXX_SCAN_FOR_MODULES OFF)
    target_compile_definitions(${snake_target} PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    if(SNAKE_RES_BASELINE)
        target_compile_definitions(${snake_target} PRIVATE SNAKE_RES_BASELINE)
    else()
        target_include_directories(${snake_target} PRIVATE "${zstd_dir}")
    endif()
    if(MSVC)
        target_compile_options(${snake_target} PRIVATE "$<$<COMPILE_LANGUAGE:CXX>:/utf-8;/Zc:preprocessor;/W4>")
    endif()
endforeach()

# DXC writes each DXIL program as a byte array (-Fh) with a C++ name (-Vn).
# The executable embeds all shader arrays, so running the game needs no shader files.
set(dxil "${CMAKE_CURRENT_BINARY_DIR}/dxil-${SNAKE_RES_BASELINE}")
file(MAKE_DIRECTORY "${dxil}")
target_include_directories(${PROJECT_NAME} PRIVATE "${shaders}" "${dxil}")

set(shader_outputs)
function(snake_shader symbol source entry profile)
	set(output "${dxil}/${symbol}.h")
	add_custom_command(OUTPUT "${output}"
		COMMAND "${SNAKE_DXC}" -T ${profile} -E ${entry} -HV 2021 -WX -O3
			-Fh "${output}" -Vn ${symbol} "${shaders}/${source}"
		DEPENDS "${SNAKE_DXC}" "${shaders}/${source}" "${shaders}/game.h" ${ARGN}
		${XX11_NINJA_JOB_POOL_ARGS}
		VERBATIM)
	set(shader_outputs ${shader_outputs} "${output}" PARENT_SCOPE)
endfunction()

snake_shader(snakeCS simulate.hlsl Simulate cs_6_0)
snake_shader(snakeVS render.hlsl Fullscreen vs_6_0 "${shaders}/font.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/labels.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/locale.hlsli")
snake_shader(snakePS render.hlsl DrawGame ps_6_0 "${shaders}/font.hlsli" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/labels.h" "${CMAKE_CURRENT_SOURCE_DIR}/shaders/locale.hlsli")
if(NOT SNAKE_RES_BASELINE)
    snake_shader(grassCS grass.hlsl Animate cs_6_0 "${common}/spine.hlsl")
    snake_shader(grassVS grass.hlsl GrassVS vs_6_0 "${common}/spine.hlsl")
    snake_shader(grassPS grass.hlsl GrassPS ps_6_0 "${common}/spine.hlsl")
endif()

# Schedule DXC alongside the PCH producer. Only the executable needs both.
add_custom_target(${PROJECT_NAME}_shaders DEPENDS ${shader_outputs})
add_dependencies(${PROJECT_NAME} ${PROJECT_NAME}_shaders)
