# Rocm.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# gpu/Rocm.cmake — AMD ROCm (amdgcn) SYCL backend strategy.
#
# Owns all knowledge of how to target AMD GPUs, including resolving which ISAs to
# build for. Declares the result through the GpuBackend primitives. Only included
# when DetectGpu.cmake resolves the ROCm backend, so the hard failures below can
# never fire on a CPU/Intel/CUDA build.
#
# SR_AMD_ARCH has NO default, for the same reason SR_CUDA_ARCH has none (see
# gpu/Cuda.cmake): a default is a guess about hardware nobody looked at. AMD is
# harsher about it than NVIDIA — amdgcn offload is compiled to final ISA with no
# forward-compatible intermediate, so a wrong arch does not merely lose codegen
# quality, it produces a binary the target GPU cannot run at all. Either the
# hardware's own answer is taken whole: several different GPUs means several
# targets, not an election between them.

include("${CMAKE_CURRENT_LIST_DIR}/AmdAgents.cmake")

sushiruntime_gpu_forget_found_arch(SR_AMD_ARCH)
sushiruntime_gpu_take_machine_arch(SR_AMD_ARCH SR_MACHINE_AMD_ARCH)
if(NOT DEFINED SR_AMD_ARCH OR SR_AMD_ARCH STREQUAL "")
    sushiruntime_gpu_read_amd_agents(_sr_gfx _sr_integrated_gfx "${SR_ROCM_TOOLKIT_ROOT}")
    if(_sr_gfx)
        set(SR_GPU_HAS_DISCRETE TRUE)
    endif()
    # A GPU inside the processor is a target where it is the only GPU or was asked for.
    if(_sr_integrated_gfx AND SR_GPU_SKIP_INTEGRATED AND SR_GPU_HAS_DISCRETE
       AND NOT SR_GPU_BACKEND_EXPLICIT)
        string(REPLACE ";" ", " _sr_integrated_report "${_sr_integrated_gfx}")
        message(STATUS
            "GPU auto-detect: skipping integrated AMD GPU (${_sr_integrated_report}) because "
            "a discrete compute GPU is active. Set SR_AMD_ARCH=${_sr_integrated_gfx} in the "
            "environment or -DSR_GPU_SKIP_INTEGRATED=OFF to build for it.")
        if(NOT _sr_gfx)
            set(SR_GPU_BACKEND_DECLINED TRUE)
            return()
        endif()
    else()
        list(APPEND _sr_gfx ${_sr_integrated_gfx})
        list(REMOVE_DUPLICATES _sr_gfx)
    endif()

    sushiruntime_gpu_resolve_arch(SR_AMD_ARCH _sr_gfx
        "rocm" "the ROCm toolkit" "GPU ISA"
        "-DSR_AMD_ARCH=gfx1030 (RDNA2), gfx1100 (RDNA3), gfx906 (Vega20)")
endif()

sushiruntime_gpu_leave_out_refused_arch(SR_AMD_ARCH "amd_gpu_" "ISA")

sushiruntime_gpu_publish_arch(SR_AMD_ARCH
    "an AMD GPU ISA"
    "^gfx([0-9a-f]+|[0-9]+(-[0-9]+)?-generic)$"
    "Use the gfx name as ROCm reports it: gfx1030, not 1030 or RDNA2."
    "AMD GPU ISAs for the SYCL amdgcn backend. One value (gfx1030) or a list for a multi-arch binary (gfx1030;gfx1100). No default: it is resolved from the ROCm toolkit's hipInfo or stated explicitly.")

string(REPLACE ";" ", " _sr_arch_report "${SR_AMD_ARCH}")
message(STATUS "GPU backend: AMD ROCm (amdgcn-amd-amdhsa ${_sr_arch_report})")

# One device per ISA (amd_gpu_gfx1030), which lets one binary carry more than one, as
# gpu/Cuda.cmake does for NVIDIA. The compiler finds AMD's device libraries in its own folder,
# where sushicore installs the newest release it reads, or in the toolkit.
foreach(_sr_arch IN LISTS SR_AMD_ARCH)
    sushiruntime_gpu_add_device("amd_gpu_${_sr_arch}")
endforeach()

sushi_sycl_takes_driver_options(_sr_takes_driver_options)
if(WIN32 AND _sr_takes_driver_options)
    # CMake links with -fuse-ld=lld-link on Windows, a name the AMD device link refuses.
    # The driver maps lld to lld-link for the host, so lld serves both links.
    set(CMAKE_CXX_USING_LINKER_DEFAULT "-fuse-ld=lld")
    set(CMAKE_CXX_USING_LINKER_LLD "-fuse-ld=lld")
endif()
