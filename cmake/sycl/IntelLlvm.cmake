# IntelLlvm.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# sycl/IntelLlvm.cmake — intel/llvm's nightly DPC++, clang++ -fsycl: the primary toolchain. The
# contract every file of this kind keeps is in sycl/Toolchains.cmake.
#
# -fsycl is an option of one unit, so a unit without a kernel compiles for the host and finds
# <sycl/sycl.hpp> through the include directory the package file puts on IntelSYCL::SYCL_CXX.

include("${CMAKE_CURRENT_LIST_DIR}/Dpcpp.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/WholeTarget.cmake")

set(SR_SYCL_TAKES_DRIVER_OPTIONS ON)
set(SR_SYCL_QUARANTINED_TESTS "")

function(sushiruntime_sycl_toolchain_find_compiler out)
    find_program(SR_CLANGXX NAMES clang++)
    set(${out} "${SR_CLANGXX}" PARENT_SCOPE)
endfunction()

macro(sushiruntime_sycl_toolchain_prepare_project)
endmacro()

# Without the headers beside the compiler a host unit cannot find <sycl/sycl.hpp>, so every unit
# takes the device pass.
macro(sushiruntime_sycl_toolchain_configure)
    if(SushiRuntime_SYCL_INCLUDE_DIR)
        set(SR_SYCL_PER_SOURCE ON)
    else()
        set(SR_SYCL_PER_SOURCE OFF)
    endif()
    message(STATUS "SYCL toolchain: intel/llvm clang++ -fsycl (${CMAKE_CXX_COMPILER})")
endmacro()

macro(sushiruntime_sycl_toolchain_publish_devices)
    sushiruntime_dpcpp_publish_devices()
endmacro()

function(sushiruntime_sycl_toolchain_apply target sources device_sources host_headers)
    sushiruntime_dpcpp_device_options(compile link)
    list(PREPEND compile -fsycl)
    list(PREPEND link -fsycl)
    if(NOT SR_SYCL_PER_SOURCE)
        sushiruntime_sycl_apply_whole_target(${target} "${sources}" "${compile}" "${link}")
        return()
    endif()

    get_target_property(type ${target} TYPE)
    set(is_linked OFF)
    if(type STREQUAL "EXECUTABLE" OR type STREQUAL "SHARED_LIBRARY")
        set(is_linked ON)
    endif()
    if(host_headers)
        if(is_linked)
            sushi_sycl_host_runtime_lib(host_library)
            if(host_library)
                target_link_libraries(${target} PRIVATE "${host_library}")
            endif()
        endif()
        return()
    endif()

    if(is_linked)
        target_link_options(${target} PRIVATE ${link})
    endif()
    if(device_sources)
        sushi_sycl_source_options(source_options ${compile})
        set_source_files_properties(${device_sources} TARGET_DIRECTORY ${target}
            PROPERTIES COMPILE_OPTIONS "${source_options}")
    endif()
endfunction()

function(sushiruntime_sycl_toolchain_runtime_folder out)
    sushiruntime_dpcpp_runtime_folder(folder)
    set(${out} "${folder}" PARENT_SCOPE)
endfunction()
