# IntelGpu.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# gpu/IntelGpu.cmake — Intel GPU SYCL backend strategy.
#
# Owns all knowledge of how to target Intel GPUs. The default compiles for spir64, which an Intel
# GPU takes at run time. When SR_INTEL_GPU_DEVICE is set, it switches to ahead-of-time compilation
# via the spir64_gen triple for that specific device (e.g. pvc, dg2, acm-g10), which removes the
# first-run JIT cost.

if(SR_INTEL_GPU_DEVICE STREQUAL "")
    message(STATUS "GPU backend: Intel GPU, compiled for at run time.")
    sushiruntime_gpu_add_device("spir64")
else()
    message(STATUS "GPU backend: Intel GPU AOT (spir64_gen -device ${SR_INTEL_GPU_DEVICE})")
    sushiruntime_gpu_add_device("spir64_gen")
    sushiruntime_gpu_add_driver_option(
        -Xsycl-target-backend=spir64_gen "-device ${SR_INTEL_GPU_DEVICE}")
endif()
