# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# Builds sr_cluster_transfer, the master that measures, and sr_cluster_transfer_worker, the
# process it sends its tasks to.

sushiruntime_program_output_directory(cluster_transfer_directory)
sushiruntime_add_dll_staging(sr_cluster_transfer_dlls "${cluster_transfer_directory}")

# add_cluster_transfer_program(<name> DEVICE_SOURCES <file>... [SOURCES <file>...])
function(add_cluster_transfer_program name)
    cmake_parse_arguments(ARG "" "" "SOURCES;DEVICE_SOURCES" ${ARGN})
    add_executable(${name} ${ARG_SOURCES} ${ARG_DEVICE_SOURCES})
    sushiruntime_apply_build_policy(${name})
    target_link_libraries(${name} PRIVATE SushiRuntime::SushiRuntime)
    set_target_properties(${name} PROPERTIES
        CXX_STANDARD 17
        CXX_STANDARD_REQUIRED ON)
    sushiruntime_apply_sycl(${name}
        SOURCES ${ARG_SOURCES} ${ARG_DEVICE_SOURCES} DEVICE_SOURCES ${ARG_DEVICE_SOURCES})
    if(WIN32)
        add_dependencies(${name} sr_cluster_transfer_dlls)
    endif()
endfunction()

add_cluster_transfer_program(sr_cluster_transfer
    SOURCES main.cpp result_sheet.cpp run_options.cpp
    DEVICE_SOURCES transfer_case.cpp)
add_cluster_transfer_program(sr_cluster_transfer_worker DEVICE_SOURCES worker.cpp)
