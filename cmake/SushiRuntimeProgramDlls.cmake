# SushiRuntimeProgramDlls.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# sushiruntime_add_dll_staging(<name> <directory>)
#   Adds the target <name>, which copies sushiruntime.dll, the SushiLog DLL and, with
#   SR_ENABLE_PROFILER, the profiler DLL into <directory> on Windows. A program built into
#   <directory> depends on <name>; one target per directory, so parallel links never race.
function(sushiruntime_add_dll_staging name directory)
    if(NOT WIN32)
        return()
    endif()
    set(profiler_dll "")
    if(SR_ENABLE_PROFILER)
        set(profiler_dll "$<TARGET_FILE:SushiProfiler::SushiProfiler>")
    endif()
    add_custom_target(${name}
        COMMAND ${CMAKE_COMMAND} -E make_directory "${directory}"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            $<TARGET_FILE:sushiruntime>
            $<TARGET_FILE:SushiLog::SushiLog>
            ${profiler_dll}
            "${directory}"
        COMMENT "Staging the runtime and its package DLLs in ${directory}")
    add_dependencies(${name} sushiruntime)
endfunction()

# sushiruntime_program_output_directory(<out_var>)
#   Sets <out_var> to the directory the programs of the current folder are built into, which
#   is per configuration under a multi-config generator.
function(sushiruntime_program_output_directory out_var)
    if(CMAKE_CONFIGURATION_TYPES)
        set(${out_var} "${CMAKE_CURRENT_BINARY_DIR}/$<CONFIG>" PARENT_SCOPE)
    else()
        set(${out_var} "${CMAKE_CURRENT_BINARY_DIR}" PARENT_SCOPE)
    endif()
endfunction()
