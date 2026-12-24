# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME dispatch_executor TIER extension INTERNAL
    SYCL
    SOURCES
        cache_budget.cpp
        cache_lease.cpp
        dispatch_executor.cpp
        dispatch_job.cpp
        dispatch_plan.cpp
        dispatch_recorder.cpp
        dispatch_run.cpp
        dispatch_settler.cpp
        held_tasks.cpp
        instance_store.cpp
        operand_pinner.cpp
        worker_buffer_cache.cpp
    DEPENDS core handle log api region machine transport wire worker_types
    PRIVATE_DEPENDS coherence frame_transport memory sycl task
    EXTERNAL SushiLog::text)
