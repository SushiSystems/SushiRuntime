# SushiRuntimeBenchmarkPrograms.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# Adds the scenario benchmarks under applications/benchmarks when SR_BUILD_BENCHMARKS is on in
# a top-level build; a project that adds SushiRuntime as a subdirectory never builds them.

function(sushiruntime_add_benchmark_programs)
    if(SR_BUILD_BENCHMARKS AND SR_IS_TOP_LEVEL)
        add_subdirectory("${PROJECT_SOURCE_DIR}/applications/benchmarks")
    endif()
endfunction()
