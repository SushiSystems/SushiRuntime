# Dpcpp.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# sycl/Dpcpp.cmake — what the two builds of DPC++, intel-llvm and oneapi, have in common: the
# spelling of the devices, the options of a device unit and of a link, and the libraries of its
# SYCL runtime.

# The SYCL runtime's major version is part of its file name (sycl8.dll, sycl9.dll), so it is matched
# by pattern. The patterns leave out the debug variants (sycl9d.dll).
set(SR_SYCL_RUNTIME_PATTERNS "sycl.dll" "sycl[0-9].dll" "sycl[0-9][0-9].dll")

# The Unified Runtime adapters, which the SYCL runtime opens by name at device discovery. A bundle
# ships those of the backends it supports, so an absent one is normal.
set(SR_SYCL_OPTIONAL_LIBRARIES
    ur_loader
    ur_adapter_opencl
    ur_adapter_cuda
    ur_adapter_level_zero
    ur_adapter_level_zero_v2
    ur_win_proxy_loader)

# sushiruntime_dpcpp_publish_devices()
#   Puts the declared devices on sushiruntime_gpu_offload as -fsycl-targets and its options.
macro(sushiruntime_dpcpp_publish_devices)
    set(SR_SYCL_DEVICES "${SR_GPU_CLANG_TRIPLES}")
    if(SR_GPU_OFFLOAD_ADDED)
        string(REPLACE ";" "," _sr_targets "${SR_GPU_CLANG_TRIPLES}")
        target_compile_options(sushiruntime_gpu_offload INTERFACE
            -fsycl-targets=${_sr_targets} ${SR_GPU_CLANG_OPTIONS})
        target_link_options(sushiruntime_gpu_offload INTERFACE
            -fsycl-targets=${_sr_targets} ${SR_GPU_CLANG_OPTIONS})
        # An ahead-of-time device lowers fp32 division and sqrt to approximations unless
        # told otherwise, so a Bitwise kernel would round apart from its host pass. The
        # device code is generated at link, so the link carries the options too.
        if(SR_DETERMINISTIC_FP)
            target_compile_options(sushiruntime_gpu_offload INTERFACE
                -foffload-fp32-prec-div -foffload-fp32-prec-sqrt)
            target_link_options(sushiruntime_gpu_offload INTERFACE
                -foffload-fp32-prec-div -foffload-fp32-prec-sqrt)
        endif()
        # The build machine's CUDA root stays out of the export set; the installed
        # SushiRuntimeConfig.cmake adds the consumer's own root (RW-74).
        set(SR_GPU_PACKAGE_NEEDS_CUDA ${SR_GPU_NVIDIA})
        if(SR_GPU_CUDA_PATH)
            target_compile_options(sushiruntime_gpu_offload INTERFACE
                "$<BUILD_INTERFACE:--cuda-path=${SR_GPU_CUDA_PATH}>")
            target_link_options(sushiruntime_gpu_offload INTERFACE
                "$<BUILD_INTERFACE:--cuda-path=${SR_GPU_CUDA_PATH}>")
        endif()
        foreach(_sr_build_option IN LISTS SR_GPU_CLANG_BUILD_OPTIONS)
            target_compile_options(sushiruntime_gpu_offload INTERFACE
                "$<BUILD_INTERFACE:${_sr_build_option}>")
            target_link_options(sushiruntime_gpu_offload INTERFACE
                "$<BUILD_INTERFACE:${_sr_build_option}>")
        endforeach()
        message(STATUS "GPU backend: SYCL targets = ${_sr_targets}")
    else()
        # spir64 alone is the driver's own default, so no option states it.
        message(STATUS "GPU backend: CPU/OpenCL (spir64 JIT); no offload triple.")
    endif()
endmacro()

# sushiruntime_dpcpp_device_options(<out_compile> <out_link>)
#   Returns the options a device unit compiles with and a binary links with: the devices of
#   sushiruntime_gpu_offload and the optimisation of device code.
function(sushiruntime_dpcpp_device_options out_compile out_link)
    set(compile "")
    set(link "")
    get_target_property(offload_compile sushiruntime_gpu_offload INTERFACE_COMPILE_OPTIONS)
    get_target_property(offload_link sushiruntime_gpu_offload INTERFACE_LINK_OPTIONS)
    if(offload_compile)
        list(APPEND compile ${offload_compile})
    endif()
    if(offload_link)
        list(APPEND link ${offload_link})
    endif()
    # Device code compiles at -O3 in every build type; Debug takes only the host code to -O0.
    # -Xarch_device reaches the frontend of every device target. The per-triple
    # -Xsycl-target-frontend spelling reaches it too, but the driver reports it unused.
    list(APPEND compile "SHELL:-Xarch_device -O3")
    list(APPEND link -O3)
    _sushi_sycl_device_link_jobs(link_jobs)
    if(link_jobs GREATER 1)
        list(APPEND link "-fsycl-max-parallel-link-jobs=${link_jobs}")
    endif()
    set(${out_compile} "${compile}" PARENT_SCOPE)
    set(${out_link} "${link}" PARENT_SCOPE)
endfunction()

# sushiruntime_dpcpp_runtime_folder(<out>)
#   Sets <out> to the folder of the SYCL runtime, which lies beside the compiler.
function(sushiruntime_dpcpp_runtime_folder out)
    get_filename_component(folder "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set(${out} "${folder}" PARENT_SCOPE)
endfunction()
