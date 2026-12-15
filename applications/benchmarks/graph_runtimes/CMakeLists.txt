# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

cmake_minimum_required(VERSION 3.20)

# Builds sr_graph_runtimes, SushiRuntime's side of the comparison. contenders/ is a CMake
# project of its own, built with the CUDA toolchain by `sr bench graph_runtimes --contenders`.

include(harness/harness_sources.cmake)

set(device_sources
    sushiruntime/chain_recording.cpp
    sushiruntime/chain_runner.cpp
    sushiruntime/fan_out_runner.cpp
    sushiruntime/pipeline_runner.cpp
    sushiruntime/rebuild_runner.cpp
    sushiruntime/record_runner.cpp
    sushiruntime/wavefront_runner.cpp)

set(sycl_host_sources
    sushiruntime/graph_session.cpp
    sushiruntime/main.cpp
    sushiruntime/sushiruntime_catalog.cpp)

add_executable(sr_graph_runtimes ${GRAPH_RUNTIMES_HARNESS_SOURCES} ${sycl_host_sources}
                                 ${device_sources})
sushiruntime_apply_build_policy(sr_graph_runtimes)
target_include_directories(sr_graph_runtimes PRIVATE
    "${CMAKE_CURRENT_SOURCE_DIR}/harness"
    "${CMAKE_CURRENT_SOURCE_DIR}/sushiruntime")
target_link_libraries(sr_graph_runtimes PRIVATE SushiRuntime::SushiRuntime)
if(WIN32)
    target_link_libraries(sr_graph_runtimes PRIVATE advapi32)
endif()
set_target_properties(sr_graph_runtimes PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON)
sushiruntime_apply_sycl(sr_graph_runtimes
    SOURCES ${sycl_host_sources} ${device_sources} DEVICE_SOURCES ${device_sources})

sushiruntime_program_output_directory(graph_runtimes_directory)
sushiruntime_add_dll_staging(sr_graph_runtimes_dlls "${graph_runtimes_directory}")
if(WIN32)
    add_dependencies(sr_graph_runtimes sr_graph_runtimes_dlls)
endif()
