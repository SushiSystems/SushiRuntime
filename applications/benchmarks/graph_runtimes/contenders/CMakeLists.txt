# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

cmake_minimum_required(VERSION 3.24)

# Builds the contenders of the graph runtime comparison with the CUDA toolkit and the host
# compiler nvcc pairs with: raw CUDA always, Taskflow when GRAPH_RUNTIMES_TASKFLOW_DIR names a
# checkout, Kokkos when find_package(Kokkos) finds an install built for CUDA. Taskflow 4 and
# Kokkos 5 need C++20, so this project compiles as C++20.

if(NOT DEFINED CMAKE_CUDA_ARCHITECTURES)
    set(CMAKE_CUDA_ARCHITECTURES native)
endif()

project(graph_runtime_contenders LANGUAGES CXX CUDA)

set(GRAPH_RUNTIMES_TASKFLOW_DIR "" CACHE PATH "Taskflow checkout: the folder that holds taskflow/")

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CUDA_STANDARD 20)
set(CMAKE_CUDA_STANDARD_REQUIRED ON)

set(harness_dir "${CMAKE_CURRENT_SOURCE_DIR}/../harness")
include("${harness_dir}/harness_sources.cmake")

add_library(graph_runtimes_harness STATIC ${GRAPH_RUNTIMES_HARNESS_SOURCES}
                                          common/contender_catalog.cpp)
target_include_directories(graph_runtimes_harness PUBLIC
    "${harness_dir}"
    "${CMAKE_CURRENT_SOURCE_DIR}/common")
if(MSVC)
    target_compile_options(graph_runtimes_harness PRIVATE /W4)
endif()
if(WIN32)
    target_link_libraries(graph_runtimes_harness PUBLIC advapi32)
endif()

# graph_runtimes_add_contender(<name> <folder>)
#   Builds <folder>/main.cu into the program <name>, linked with the harness.
function(graph_runtimes_add_contender name folder)
    add_executable(${name} "${folder}/main.cu")
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/${folder}")
    target_link_libraries(${name} PRIVATE graph_runtimes_harness)
endfunction()

graph_runtimes_add_contender(raw_cuda_graph_runtimes raw_cuda)

if(GRAPH_RUNTIMES_TASKFLOW_DIR)
    graph_runtimes_add_contender(taskflow_graph_runtimes taskflow)
    target_include_directories(taskflow_graph_runtimes PRIVATE "${GRAPH_RUNTIMES_TASKFLOW_DIR}")
    target_compile_options(taskflow_graph_runtimes PRIVATE
        $<$<COMPILE_LANGUAGE:CUDA>:--extended-lambda>)
else()
    message(STATUS "graph_runtimes: GRAPH_RUNTIMES_TASKFLOW_DIR is empty; Taskflow is skipped")
endif()

find_package(Kokkos CONFIG QUIET)
if(Kokkos_FOUND)
    graph_runtimes_add_contender(kokkos_graph_runtimes kokkos)
    target_link_libraries(kokkos_graph_runtimes PRIVATE Kokkos::kokkos)
else()
    message(STATUS "graph_runtimes: no Kokkos install found (set Kokkos_ROOT); Kokkos is skipped")
endif()
