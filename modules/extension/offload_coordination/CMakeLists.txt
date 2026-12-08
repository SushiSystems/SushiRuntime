# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME offload_coordination TIER extension INTERNAL
    SOURCES
        device_profile_wire.cpp
        handle_ownership.cpp
        held_nodes.cpp
        offload_dispatcher.cpp
        producer_table.cpp
        rule_placement.cpp
        sink_part_end.cpp
        task_resubmission.cpp
        worker_directory.cpp
        worker_executor_source.cpp
        worker_part_runner.cpp
    DEPENDS core handle log machine placement api task device_profile partition_session transport wire link_security cluster_load buffer_exchange pending_tasks
    PRIVATE_DEPENDS region partitioning)
