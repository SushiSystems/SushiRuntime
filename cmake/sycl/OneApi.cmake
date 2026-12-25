# OneApi.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# sycl/OneApi.cmake — Intel's commercial DPC++, icpx or icx-cl on Windows. The contract every file
# of this kind keeps is in sycl/Toolchains.cmake.

include("${CMAKE_CURRENT_LIST_DIR}/Dpcpp.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/WholeTarget.cmake")

set(SR_SYCL_TAKES_DRIVER_OPTIONS ON)
set(SR_SYCL_QUARANTINED_TESTS "")

function(sushiruntime_sycl_toolchain_find_compiler out)
    set(compiler "")
    if(WIN32 AND DEFINED ENV{CMPLR_ROOT})
        set(compiler "$ENV{CMPLR_ROOT}/bin/icx-cl.exe")
    endif()
    set(${out} "${compiler}" PARENT_SCOPE)
endfunction()

# icx-cl needs its runtime library folders on the linker's search line to survive CMake's compiler
# probe (LNK1104). They are taken from the compiler's own folder.
macro(sushiruntime_sycl_toolchain_prepare_project)
    if(WIN32 AND CMAKE_CXX_COMPILER MATCHES "icx-cl")
        get_filename_component(_sr_compiler_dir "${CMAKE_CXX_COMPILER}" DIRECTORY)
        get_filename_component(_sr_compiler_root "${_sr_compiler_dir}" DIRECTORY)
        foreach(_sr_lib_path "${_sr_compiler_root}/lib" "${_sr_compiler_root}/lib/intel64")
            if(EXISTS "${_sr_lib_path}")
                foreach(_sr_kind IN ITEMS EXE SHARED MODULE)
                    string(APPEND CMAKE_${_sr_kind}_LINKER_FLAGS
                        " /Qoption,link,/LIBPATH:\"${_sr_lib_path}\"")
                endforeach()
            endif()
        endforeach()
        string(APPEND CMAKE_CXX_FLAGS " -fsycl")
        list(APPEND CMAKE_PREFIX_PATH "${_sr_compiler_root}/lib/cmake/IntelSYCL")
    endif()
endmacro()

# add_sycl_to_target() of the IntelSYCL package works on whole targets.
macro(sushiruntime_sycl_toolchain_configure)
    set(SR_SYCL_PER_SOURCE OFF)
    message(STATUS "SYCL toolchain: Intel oneAPI commercial (${CMAKE_CXX_COMPILER})")
endmacro()

macro(sushiruntime_sycl_toolchain_publish_devices)
    sushiruntime_dpcpp_publish_devices()
endmacro()

function(sushiruntime_sycl_toolchain_apply target sources device_sources host_headers)
    sushi_sycl_device_options(compile link)
    # The package's add_sycl_to_target() gives -fsycl itself.
    list(REMOVE_ITEM compile -fsycl)
    list(REMOVE_ITEM link -fsycl)
    sushiruntime_sycl_apply_whole_target(${target} "${sources}" "${compile}" "${link}")
endfunction()

function(sushiruntime_sycl_toolchain_runtime_folder out)
    sushiruntime_dpcpp_runtime_folder(folder)
    set(${out} "${folder}" PARENT_SCOPE)
endfunction()
