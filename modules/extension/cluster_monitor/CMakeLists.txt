# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME cluster_monitor TIER extension INTERNAL
    SOURCES
        cluster_monitor.cpp
        cluster_monitor_step.cpp
    DEPENDS core log transport pending_tasks
    PRIVATE_DEPENDS wire frame_transport offload_coordination)
