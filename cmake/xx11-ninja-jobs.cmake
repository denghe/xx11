# Limit Ninja's compile, link, and precompiled-header work to one fewer logical CPU.
include_guard(GLOBAL)

if(CMAKE_GENERATOR MATCHES "^Ninja")
    cmake_host_system_information(RESULT _xx11_logical_processors
        QUERY NUMBER_OF_LOGICAL_CORES)
    if(_xx11_logical_processors MATCHES "^[0-9]+$" AND _xx11_logical_processors GREATER 1)
        math(EXPR _xx11_ninja_jobs "${_xx11_logical_processors} - 1")
    else()
        set(_xx11_ninja_jobs 1)
    endif()

    set_property(GLOBAL APPEND PROPERTY JOB_POOLS xx11_ninja=${_xx11_ninja_jobs})
    set(CMAKE_JOB_POOL_COMPILE xx11_ninja)
    set(CMAKE_JOB_POOL_LINK xx11_ninja)
    set(CMAKE_JOB_POOL_PRECOMPILE_HEADER xx11_ninja)
    set(XX11_NINJA_JOB_POOL_ARGS JOB_POOL xx11_ninja)
    message(STATUS "xx11 Ninja job pool: ${_xx11_ninja_jobs} (logical processors: ${_xx11_logical_processors})")
else()
    set(XX11_NINJA_JOB_POOL_ARGS)
endif()
