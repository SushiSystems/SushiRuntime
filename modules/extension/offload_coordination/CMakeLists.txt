# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME offload_coordination TIER extension INTERNAL
    SOURCES
        buffer_sharing.cpp
        current_handles.cpp
        device_pick.cpp
        device_profile_wire.cpp
        handle_ownership.cpp
        held_nodes.cpp
        local_completion.cpp
        node_return.cpp
        node_sender.cpp
        offload_attempts.cpp
        offload_dispatcher.cpp
        offload_marker.cpp
        peer_departure.cpp
        policy_pick.cpp
        producer_table.cpp
        rebuild_order.cpp
        refused_connections.cpp
        result_settler.cpp
        rule_placement.cpp
        sink_part_end.cpp
        target_pick.cpp
        task_sender.cpp
        transfer_frames.cpp
        worker_admission.cpp
        worker_directory.cpp
        worker_executor_source.cpp
        worker_part_runner.cpp
    DEPENDS core handle log machine placement api task device_profile partition_session transport wire cluster_load pending_tasks
    PRIVATE_DEPENDS region partitioning buffer_exchange frame_transport)
