# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME task TIER engine INTERNAL
    SYCL
    SOURCES dispatch_device.cpp dispatch_events.cpp join_device.cpp kernel_pointers.cpp node_host_run.cpp node_placement.cpp node_widths.cpp queue_part_runner.cpp routed_part_runner.cpp run_work_scope.cpp split_dispatch.cpp
        task_submission.cpp
        usm_placement_memory.cpp
    DEPENDS core handle machine report region
    PRIVATE_DEPENDS sycl)
