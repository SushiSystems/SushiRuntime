# CpuFallback.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# gpu/CpuFallback.cmake — portable CPU / OpenCL SYCL backend strategy.
#
# The no-accelerator path. The CPU is already seeded by GpuBackend, so there is nothing to add
# here. This file exists so the dispatch in DetectGpu.cmake is total and the "no
# GPU" case is an explicit, named strategy rather than a silent else-branch.

message(STATUS "GPU backend: CPU — no accelerator toolkit detected.")
