# SushiRuntimeOptions.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# Declares every option a person or the CLI sets. The logic that reads each one lives in
# the file named beside it. Included before project().
#
# Declared elsewhere: SUSHI_SYCL_TOOLCHAIN and the other SYCL settings by sushicore's
# modules, SR_GCC_TOOLCHAIN in Sycl.cmake, and the GPU options in cmake/gpu/, which rewrite
# their own values after probing the machine.

if(CMAKE_SOURCE_DIR STREQUAL CMAKE_CURRENT_SOURCE_DIR)
    set(SR_IS_TOP_LEVEL ON)
else()
    set(SR_IS_TOP_LEVEL OFF)
endif()

# What is built.
option(SR_ENABLE_DISTRIBUTED "Build the distributed module" OFF)
option(SR_BUILD_TESTS "Build the test programs" OFF)
option(SR_BUILD_BENCHMARKS
    "Build the benchmarks: the test tree's with SR_BUILD_TESTS, applications/benchmarks at top level"
    ON)
option(SR_BUILD_EXAMPLES "Build applications/examples" ${SR_IS_TOP_LEVEL})
option(SR_HEADER_CHECKS
    "Compile every public header alone in a unit of its own (opt-in verification)"
    OFF)
option(SR_GPU_SKIP_INTEGRATED
    "In SR_GPU_BACKEND=auto, skip integrated AMD GPUs when a discrete compute GPU is active"
    ON)

# What the runtime reports to SushiProfiler (modules/foundation/profile). The settings reach
# the code through the generated profile_config.hpp and no compile definition, so a change of
# the level rebuilds the files that use a zone and no others.
option(SR_ENABLE_PROFILER "Report zones, values and device spans to SushiProfiler" ON)
set(SR_PROFILE_LEVEL 2 CACHE STRING
    "Deepest zone level compiled in: 0 none, 1 stages, 2 fine zones, 3 per-element zones")
set_property(CACHE SR_PROFILE_LEVEL PROPERTY STRINGS 0 1 2 3)
if(NOT SR_PROFILE_LEVEL MATCHES "^[0-3]$")
    message(FATAL_ERROR
        "SR_PROFILE_LEVEL='${SR_PROFILE_LEVEL}' is not a zone level. Use 0 (none), 1 (stages), "
        "2 (fine zones) or 3 (per-element zones).")
endif()

# How it is compiled (Determinism.cmake, Optimization.cmake, Sanitizers.cmake).
option(SR_THREAD_SANITIZER
    "Build with ThreadSanitizer, off Windows; set by the CLI's tsan tree, never implied by a build type"
    OFF)
option(SR_DETERMINISTIC_FP
    "Compile under the reproducible floating-point contract: no fast-math, no FMA contraction"
    ON)
option(SR_NATIVE_ARCH
    "Target the build machine's ISA; never for a binary that leaves that machine" OFF)
option(SR_ANY_MACHINE
    "Compile kernels for every GPU the toolchain reaches, for a binary that leaves this machine" OFF)
if(SR_ANY_MACHINE AND SR_NATIVE_ARCH)
    message(FATAL_ERROR
        "SR_ANY_MACHINE builds for processors nobody has seen, and SR_NATIVE_ARCH for this one "
        "alone. Turn one of them off.")
endif()

# Install (SushiRuntimeInstall.cmake, SushiRuntimePackaging.cmake). ON also for a parent
# that adds this tree: a parent that exports a target linking the runtime needs the
# runtime in an export set.
option(SR_INSTALL "Add the install rules and the package files" ON)
