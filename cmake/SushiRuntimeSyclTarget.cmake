# SushiRuntimeSyclTarget.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# The SYCL policy of this tree's targets, in one place. A unit compiles for the device only
# when it instantiates a kernel and its target names it in DEVICE_SOURCES; every other unit
# compiles for the host, and finds <sycl/sycl.hpp> through IntelSYCL::SYCL_CXX. How a unit takes
# the pass and what a binary links with is the toolchain's answer (cmake/sycl/). The device targets
# come from sushiruntime_gpu_offload (cmake/gpu/GpuBackend.cmake). Included after
# sushiruntime_gpu_finalize().

if(NOT SR_SYCL_PER_SOURCE)
    message(STATUS "SushiRuntime: every unit takes the device pass, since SR_SYCL_TOOLCHAIN="
                   "${SR_SYCL_TOOLCHAIN} gives it to whole targets here")
endif()

if(CMAKE_CXX_FLAGS MATCHES "(^| )-fsycl( |$)")
    message(WARNING
        "CMAKE_CXX_FLAGS holds -fsycl, so every unit of this tree takes the device pass. "
        "SushiRuntime gives -fsycl to the units that instantiate a kernel; drop it from "
        "CMAKE_CXX_FLAGS.")
endif()

# sushiruntime_apply_sycl(<target> [SOURCES <file>...] [DEVICE_SOURCES <file>...]
#                         [HOST_HEADERS] [DEVICE_LINK])
#   Applies the SYCL policy to <target>. Where a unit takes the device pass alone
#   (SR_SYCL_PER_SOURCE):
#     - DEVICE_SOURCES compiles only those sources for the device, and an executable or a shared
#       library links the device code of its objects where the toolchain has such a link.
#     - DEVICE_LINK says so for a target with no device source of its own, whose object libraries
#       carry the device code. It is what a target without either keyword does as well.
#     - HOST_HEADERS gives an executable or a library the SYCL headers and the host's SYCL runtime,
#       with no device link.
#   Elsewhere SOURCES are registered with add_sycl_to_target() and every unit of <target> takes the
#   device pass.
function(sushiruntime_apply_sycl target)
    cmake_parse_arguments(ARG "HOST_HEADERS;DEVICE_LINK" "" "SOURCES;DEVICE_SOURCES" ${ARGN})
    if(ARG_UNPARSED_ARGUMENTS)
        message(FATAL_ERROR
            "sushiruntime_apply_sycl(${target}): unexpected '${ARG_UNPARSED_ARGUMENTS}'.")
    endif()
    if(ARG_HOST_HEADERS AND (ARG_DEVICE_LINK OR ARG_DEVICE_SOURCES))
        message(FATAL_ERROR
            "sushiruntime_apply_sycl(${target}): HOST_HEADERS excludes DEVICE_LINK and DEVICE_SOURCES.")
    endif()

    get_target_property(target_sources ${target} SOURCES)
    foreach(source IN LISTS ARG_DEVICE_SOURCES)
        if(NOT source IN_LIST target_sources)
            message(FATAL_ERROR
                "sushiruntime_apply_sycl(${target}): DEVICE_SOURCES names '${source}', which is "
                "not a source of ${target}. List it under the target's sources as well.")
        endif()
    endforeach()

    sushiruntime_sycl_toolchain_apply(${target}
        "${ARG_SOURCES}" "${ARG_DEVICE_SOURCES}" "${ARG_HOST_HEADERS}")
endfunction()
