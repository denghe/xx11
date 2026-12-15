# Compile DXIL into the library so applications don't need a runtime DXC install.
find_program(XX_DXC dxc HINTS
	"$ENV{WindowsSdkVerBinPath}/x64"
	"C:/Program Files (x86)/Windows Kits/10/bin/${CMAKE_VS_WINDOWS_TARGET_PLATFORM_VERSION}/x64"
	REQUIRED)
set(quad_generated "${CMAKE_CURRENT_BINARY_DIR}/quad_dxil")
file(MAKE_DIRECTORY "${quad_generated}")
target_include_directories(xx PRIVATE "${quad_generated}")
target_compile_definitions(xx PUBLIC XX_ENABLE_MODERN_QUAD=1)

function(xx_quad_shader symbol file stage entry)
	set(output "${quad_generated}/${symbol}.h")
	set(source "${CMAKE_CURRENT_SOURCE_DIR}/src/xx_quad_${file}.hlsl")
	add_custom_command(OUTPUT "${output}"
		COMMAND "${XX_DXC}" -T ${stage}_6_6 -E ${entry} -HV 2021 -O3 -WX
			-enable-16bit-types -Qstrip_debug -Qstrip_reflect ${ARGN}
			-Fh "${output}" -Vn ${symbol} "${source}"
		DEPENDS "${source}" "${XX_DXC}" VERBATIM)
	target_sources(xx PRIVATE "${output}")
endfunction()

xx_quad_shader(tinyMS mesh ms MeshMain -DSPRITES=0)
xx_quad_shader(tinyPS mesh ps PixelMain -DSPRITES=0)
xx_quad_shader(spriteMS mesh ms MeshMain -DSPRITES=1)
xx_quad_shader(spritePS mesh ps PixelMain -DSPRITES=1)
xx_quad_shader(clearCS bins cs Clear)
xx_quad_shader(binCS bins cs Bin)
xx_quad_shader(resolveVS bins vs Fullscreen)
foreach(side RANGE 1 4)
	xx_quad_shader(resolvePS${side} bins ps Resolve -DSIDE=${side})
endforeach()
xx_quad_shader(backgroundPS bins ps Background)
xx_quad_shader(sourcePS bins ps Source)
