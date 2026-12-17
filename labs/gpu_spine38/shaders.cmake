if(NOT TARGET gpu_spine38)
    add_library(gpu_spine38 INTERFACE)
    target_include_directories(gpu_spine38 INTERFACE "${CMAKE_CURRENT_LIST_DIR}")
    target_link_libraries(gpu_spine38 INTERFACE spine d3d12 dxgi)
    target_compile_features(gpu_spine38 INTERFACE cxx_std_20)
    target_compile_definitions(gpu_spine38 INTERFACE WIN32_LEAN_AND_MEAN NOMINMAX)
endif()

find_program(SPINE_DXC dxc HINTS
    "C:/Program Files (x86)/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64"
    "C:/Program Files (x86)/Windows Kits/10/bin/10.0.26100.0/x64"
    "C:/Program Files (x86)/Windows Kits/10/bin/10.0.22621.0/x64" REQUIRED)

function(spine_shader id file entry stage)
    set(dxil "${CMAKE_CURRENT_BINARY_DIR}/sm6_${id}.dxil")
    add_custom_command(OUTPUT "${dxil}"
        COMMAND "${SPINE_DXC}" -HV 2018 -O3 -Ges -T "${stage}_6_0" -E "${entry}"
            -I "${CMAKE_CURRENT_FUNCTION_LIST_DIR}" ${ARGN} -Fo "${dxil}" "${file}"
        DEPENDS "${file}" "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/spine.hlsl" VERBATIM)
    set_property(GLOBAL APPEND PROPERTY "${PROJECT_NAME}_dxil" "${dxil}")
    set_property(GLOBAL APPEND_STRING PROPERTY "${PROJECT_NAME}_rc" "${id} RCDATA \"${dxil}\"\n")
endfunction()

function(spine_runtime target)
    get_property(blobs GLOBAL PROPERTY "${target}_dxil")
    get_property(content GLOBAL PROPERTY "${target}_rc")
    set(rc "${CMAKE_CURRENT_BINARY_DIR}/shaders.rc")
    file(CONFIGURE OUTPUT "${rc}" CONTENT "${content}" @ONLY)
    add_custom_target(${target}_sm6 DEPENDS ${blobs})
    add_dependencies(${target} ${target}_sm6)
    set_source_files_properties("${rc}" PROPERTIES OBJECT_DEPENDS "${blobs}")
    target_sources(${target} PRIVATE "${rc}")
    target_link_libraries(${target} PRIVATE gpu_spine38)
endfunction()
