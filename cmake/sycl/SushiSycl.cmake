# SushiSycl.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# sycl/SushiSycl.cmake — what the build knows of the SushiSYCL toolchain and nothing else does.
#
# The host compiler stays a plain clang++. The package's add_sycl_to_target() puts the driver
# sushisycl++ in front of it, which compiles the units it is given for the devices of
# SUSHISYCL_TARGETS and passes every other unit on. The device images are in the objects, so a
# binary has no device link and takes no link option.

# sushiruntime_sushisycl_configure()
#   Finds the package and puts its headers and its library on IntelSYCL::SYCL_CXX, the name every
#   target of this tree links for SYCL.
function(sushiruntime_sushisycl_configure)
    find_package(SushiSYCL CONFIG REQUIRED)
    if(NOT TARGET SushiSYCL::Compiler)
        message(FATAL_ERROR
            "The SushiSYCL package in ${SushiSYCL_DIR} holds no sushisycl++. Build it with its "
            "applications.")
    endif()
    # An imported target is visible only in the directory that created it, and
    # add_sycl_to_target() is called from the modules' own.
    set_target_properties(SushiSYCL::SushiSYCL SushiSYCL::Compiler PROPERTIES
        IMPORTED_GLOBAL TRUE)
    if(NOT TARGET IntelSYCL::SYCL_CXX)
        add_library(IntelSYCL::SYCL_CXX INTERFACE IMPORTED GLOBAL)
    endif()
    set_property(TARGET IntelSYCL::SYCL_CXX APPEND PROPERTY
        INTERFACE_LINK_LIBRARIES SushiSYCL::SushiSYCL)
    message(STATUS "SYCL toolchain: SushiSYCL ${SushiSYCL_VERSION} (${SushiSYCL_DIR}), "
                   "host units by ${CMAKE_CXX_COMPILER}")
endfunction()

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
