include_guard(GLOBAL)

function(xx_configure_example target)
	target_include_directories(${target} PRIVATE "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../examples/common")
	target_compile_features(${target} PRIVATE cxx_std_23)
	set_target_properties(${target} PROPERTIES
		CXX_EXTENSIONS OFF
		CXX_SCAN_FOR_MODULES OFF
	)

	if(MSVC)
		target_compile_options(${target} PRIVATE
			/utf-8
			/bigobj
			/fp:fast
			/MP
			$<$<COMPILE_LANGUAGE:C>:/std:c17>
		)
		if(NOT XX_DEV_FAST)
			target_compile_options(${target} PRIVATE
				$<$<CONFIG:MinSizeRel>:/GL>
				$<$<CONFIG:Release>:/GL>
				$<$<CONFIG:RelWithDebInfo>:/GL>
			)
		endif()
		target_compile_definitions(${target} PRIVATE
			UNICODE _UNICODE
			$<$<CONFIG:MinSizeRel>:_SECURE_SCL=0>
			$<$<CONFIG:MinSizeRel>:_HAS_ITERATOR_DEBUGGING=0>
			$<$<CONFIG:Release>:_SECURE_SCL=0>
			$<$<CONFIG:Release>:_HAS_ITERATOR_DEBUGGING=0>
			$<$<CONFIG:RelWithDebInfo>:_SECURE_SCL=0>
			$<$<CONFIG:RelWithDebInfo>:_HAS_ITERATOR_DEBUGGING=0>
		)
		if(NOT XX_DEV_FAST)
			target_link_options(${target} PRIVATE
				$<$<CONFIG:MinSizeRel>:/LTCG>
				$<$<CONFIG:Release>:/LTCG>
				$<$<CONFIG:RelWithDebInfo>:/LTCG>
			)
		endif()
		target_link_options(${target} PRIVATE
			$<$<CONFIG:Debug>:/NODEFAULTLIB:libcmtd.lib>
			$<$<CONFIG:MinSizeRel>:/NODEFAULTLIB:libcmt.lib>
			$<$<CONFIG:Release>:/NODEFAULTLIB:libcmt.lib>
			$<$<CONFIG:RelWithDebInfo>:/NODEFAULTLIB:libcmt.lib>
		)
		set_target_properties(${target} PROPERTIES
			VS_DEBUGGER_WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
		)
	else()
		target_compile_options(${target} PRIVATE -Wno-invalid-offsetof)
	endif()
endfunction()
