# SushiSycl.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# sycl/SushiSycl.cmake — SushiSYCL, whose driver sushisycl++ runs in front of a plain clang++. The
# contract every file of this kind keeps is in sycl/Toolchains.cmake.
#
# add_sycl_to_target() of its package puts the driver in front of the units it is given and compiles
# them for the devices of SUSHISYCL_TARGETS. The device images are in the objects, so a binary has
# no device link and takes no link option.

set(SR_SYCL_TAKES_DRIVER_OPTIONS OFF)
# The library opens the backends beside it by name.
set(SR_SYCL_RUNTIME_PATTERNS "sushisycl.dll" "sushisycl_backend_*.dll")
set(SR_SYCL_OPTIONAL_LIBRARIES "")
set(SR_SYCL_QUARANTINED_TESTS "")

function(sushiruntime_sycl_toolchain_find_compiler out)
    find_program(SR_CLANGXX NAMES clang++)
    set(${out} "${SR_CLANGXX}" PARENT_SCOPE)
endfunction()

macro(sushiruntime_sycl_toolchain_prepare_project)
endmacro()

macro(sushiruntime_sycl_toolchain_configure)
    set(SR_SYCL_PER_SOURCE ON)
    message(STATUS "SYCL toolchain: SushiSYCL ${SushiSYCL_VERSION} (${SushiSYCL_DIR}), "
                   "host units by ${CMAKE_CXX_COMPILER}")
endmacro()

# sushiruntime_sushisycl_targets(<out> <triple>...)
#   Sets <out> to the devices sushisycl++ compiles for, from the triples the GPU backends declared.
#   The CPU is `host`. spir64 stands for an Intel GPU alone, so it stays only where one is asked
#   for. An option of another driver has no meaning here and is refused.
function(sushiruntime_sushisycl_targets out)
    set(targets ${ARGN})
    if(NOT "intel" IN_LIST SR_GPU_BACKEND_RESOLVED)
        list(REMOVE_ITEM targets spir64)
    endif()
    foreach(target IN LISTS targets)
        if(NOT target MATCHES "^(nvidia_gpu_sm_[0-9]+|amd_gpu_gfx[0-9a-f]+|spir64)$")
            message(FATAL_ERROR
                "SushiSYCL compiles for no '${target}'. It takes the architectures of SR_CUDA_ARCH "
                "and SR_AMD_ARCH, and Intel GPUs without SR_INTEL_GPU_DEVICE.")
        endif()
    endforeach()
    set(${out} ${targets} host PARENT_SCOPE)
endfunction()

# The list follows SR_GPU_BACKEND and the architectures at every configure, so the cache never keeps
# the devices of an earlier one.
macro(sushiruntime_sycl_toolchain_publish_devices)
    sushiruntime_sushisycl_targets(SR_SYCL_DEVICES ${SR_GPU_CLANG_TRIPLES})
    set(SUSHISYCL_TARGETS "${SR_SYCL_DEVICES}" CACHE INTERNAL "Devices sushisycl++ compiles for")
    message(STATUS "GPU backend: SushiSYCL targets = ${SUSHISYCL_TARGETS}")
endmacro()

function(sushiruntime_sycl_toolchain_apply target sources device_sources host_headers)
    if(device_sources)
        add_sycl_to_target(TARGET ${target} SOURCES ${device_sources})
    endif()
endfunction()

function(sushiruntime_sycl_toolchain_runtime_folder out)
    get_target_property(library SushiSYCL::SushiSYCL LOCATION)
    get_filename_component(folder "${library}" DIRECTORY)
    set(${out} "${folder}" PARENT_SCOPE)
endfunction()
