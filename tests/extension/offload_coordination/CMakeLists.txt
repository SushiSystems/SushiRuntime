# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE offload_coordination
    SOURCES
        compile_offload_coordination_log_category.cpp
        test_buffer_sharing.cpp
        test_current_handles.cpp
        test_device_pick.cpp
        test_device_profile_wire.cpp
        test_handle_ownership.cpp
        test_held_nodes.cpp
        test_local_completion.cpp
        test_node_return.cpp
        test_node_sender.cpp
        test_offload_attempts.cpp
        test_offload_dispatcher.cpp
        test_offload_handles.cpp
        test_offload_marker.cpp
        test_peer_departure.cpp
        test_policy_pick.cpp
        test_producer_table.cpp
        test_rebuild_order.cpp
        test_refused_connections.cpp
        test_result_settler.cpp
        test_rule_placement.cpp
        test_sink_part_end.cpp
        test_target_pick.cpp
        test_task_description.cpp
        test_task_sender.cpp
        test_transfer_frames.cpp
        test_worker_admission.cpp
        test_worker_chooser.cpp
        test_worker_directory.cpp
        test_worker_executor_source.cpp
        test_worker_part_runner.cpp)
