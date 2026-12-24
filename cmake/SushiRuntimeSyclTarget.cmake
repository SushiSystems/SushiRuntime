# SushiRuntimeSyclTarget.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# The SYCL policy of this tree's targets, in one place. A unit compiles for the device only
# when it instantiates a kernel and its target names it in DEVICE_SOURCES; every other unit
# compiles for the host, and finds <sycl/sycl.hpp> through the include directory cmake/Sycl.cmake
# puts on IntelSYCL::SYCL_CXX. An executable or a shared library links with the device options,
# which is what pulls the device images out of the objects that carry them. The device targets
# come from sushiruntime_gpu_offload (cmake/gpu/GpuBackend.cmake). Included after
# sushiruntime_gpu_finalize().

# SR_SYCL_PER_SOURCE: whether a single unit can be given the device pass. It can on sushisycl,
# whose driver takes units, and on intel-llvm, where -fsycl is an option of one unit, once the
# toolchain's SYCL headers are found. On the other toolchains add_sycl_to_target() works on whole
# targets, and every unit takes the pass.
if(SR_SYCL_TOOLCHAIN STREQUAL "sushisycl"
   OR (SR_SYCL_TOOLCHAIN STREQUAL "intel-llvm" AND SR_SYCL_INCLUDE_DIR))
    set(SR_SYCL_PER_SOURCE ON)
else()
    set(SR_SYCL_PER_SOURCE OFF)
    message(STATUS "SushiRuntime: every unit takes the device pass "
                   "(toolchain='${SR_SYCL_TOOLCHAIN}', sycl headers='${SR_SYCL_INCLUDE_DIR}')")
endif()

if(CMAKE_CXX_FLAGS MATCHES "(^| )-fsycl( |$)")
    message(WARNING
        "CMAKE_CXX_FLAGS holds -fsycl, so every unit of this tree takes the device pass. "
        "SushiRuntime gives -fsycl to the units that instantiate a kernel; drop it from "
        "CMAKE_CXX_FLAGS.")
endif()

# sushiruntime_sycl_device_options(<out_compile> <out_link>)
#   Returns the options a device unit compiles with and a binary links with: -fsycl on
#   intel-llvm, where no package target carries it, and the device targets of
#   sushiruntime_gpu_offload.
function(sushiruntime_sycl_device_options out_compile out_link)
    set(compile "")
    set(link "")
    if(SR_SYCL_TOOLCHAIN STREQUAL "intel-llvm")
        set(compile -fsycl)
        set(link -fsycl)
    endif()
    if(TARGET sushiruntime_gpu_offload)
        get_target_property(offload_compile sushiruntime_gpu_offload INTERFACE_COMPILE_OPTIONS)
        get_target_property(offload_link sushiruntime_gpu_offload INTERFACE_LINK_OPTIONS)
        if(offload_compile)
            list(APPEND compile ${offload_compile})
        endif()
        if(offload_link)
            list(APPEND link ${offload_link})
        endif()
    endif()
    if(SR_SYCL_TOOLCHAIN STREQUAL "intel-llvm" OR SR_SYCL_TOOLCHAIN STREQUAL "oneapi")
        # Device code compiles at -O3 in every build type; Debug takes only the host code to -O0.
        # -Xarch_device reaches the frontend of every device target. The per-triple
        # -Xsycl-target-frontend spelling reaches it too, but the driver reports it unused.
        list(APPEND compile "SHELL:-Xarch_device -O3")
        list(APPEND link -O3)
        _sushi_sycl_device_link_jobs(_sr_link_jobs)
        if(_sr_link_jobs GREATER 1)
            list(APPEND link "-fsycl-max-parallel-link-jobs=${_sr_link_jobs}")
        endif()
    endif()
    set(${out_compile} "${compile}" PARENT_SCOPE)
    set(${out_link} "${link}" PARENT_SCOPE)
endfunction()

# sushiruntime_apply_sycl(<target> [SOURCES <file>...] [DEVICE_SOURCES <file>...]
#                         [HOST_HEADERS] [DEVICE_LINK])
#   Applies the SYCL policy to <target>. Where a unit takes the device pass alone
#   (SR_SYCL_PER_SOURCE):
#     - HOST_HEADERS gives an executable or library the SYCL headers and host SYCL runtime import
#       library with no -fsycl device link.
#     - DEVICE_LINK attaches the device link options without compiling device sources (for shared
#       libraries or tier test executables linking object libraries that carry device code).
#     - DEVICE_SOURCES compiles only those sources for the device and links with the device options.
#   On sushisycl no binary has a device link, and IntelSYCL::SYCL_CXX carries the SYCL library.
#   On toolchains without per-source compilation, SOURCES are registered with add_sycl_to_target()
#   and every unit of <target> takes the device options.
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

    sushiruntime_sycl_device_options(device_compile device_link)
    get_target_property(type ${target} TYPE)

    if(NOT SR_SYCL_PER_SOURCE)
        if(type STREQUAL "EXECUTABLE" OR type STREQUAL "SHARED_LIBRARY")
            target_link_options(${target} PRIVATE ${device_link})
        endif()
        if(ARG_SOURCES)
            add_sycl_to_target(TARGET ${target} SOURCES ${ARG_SOURCES})
        endif()
        target_compile_options(${target} PRIVATE ${device_compile})
        return()
    endif()

    if(SR_SYCL_TOOLCHAIN STREQUAL "sushisycl")
        if(ARG_DEVICE_SOURCES)
            add_sycl_to_target(TARGET ${target} SOURCES ${ARG_DEVICE_SOURCES})
        endif()
        return()
    endif()

    if(ARG_HOST_HEADERS)
        if(type STREQUAL "EXECUTABLE" OR type STREQUAL "SHARED_LIBRARY")
            sushi_sycl_host_runtime_lib(_sr_host_lib)
            if(_sr_host_lib)
                target_link_libraries(${target} PRIVATE "${_sr_host_lib}")
            endif()
        endif()
        return()
    endif()

    if(type STREQUAL "EXECUTABLE" OR type STREQUAL "SHARED_LIBRARY")
        target_link_options(${target} PRIVATE ${device_link})
    endif()

    if(ARG_DEVICE_SOURCES)
        sushi_sycl_source_options(source_options ${device_compile})
        set_source_files_properties(${ARG_DEVICE_SOURCES} TARGET_DIRECTORY ${target}
            PROPERTIES COMPILE_OPTIONS "${source_options}")
    endif()
endfunction()
