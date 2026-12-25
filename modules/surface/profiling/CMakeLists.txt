# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME profiling TIER surface
    SYCL
    SOURCES
        device_source.cpp
        device_track_name.cpp
        profiled_runtime.cpp
        register_profiler_parts.cpp
        run_queue.cpp
        runtime_environment.cpp
        span_loss_tally.cpp
    DEPENDS
        core
        api
        report
        log
        machine
    PRIVATE_DEPENDS
        profile
        execution
        context_access
        device
        sycl
    PUBLIC_EXTERNAL SushiProfiler::SushiProfiler)
