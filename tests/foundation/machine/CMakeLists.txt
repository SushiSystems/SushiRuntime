# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE machine
    SOURCES
        compile_band_map.cpp
        compile_bounded_band_map.cpp
        compile_byte_runs.cpp
        compile_checked_count.cpp
        compile_cost_term.cpp
        compile_device_description.cpp
        compile_device_facts.cpp
        compile_device_kind.cpp
        compile_operand_map.cpp
        compile_operating_system.cpp
        compile_panel_map.cpp
        compile_part_kernels.cpp
        compile_pin_policy.cpp
        compile_replay_lanes.cpp
        compile_split_join.cpp
        compile_whole_map.cpp
        compile_windowed_band_map.cpp
        compile_worker_pool.cpp
        test_device_filter.cpp
        test_local_part_kernels.cpp
        test_node_facts.cpp
        test_node_label.cpp
        test_node_split.cpp
        test_link_bandwidth.cpp
        test_part_cost.cpp
        test_part_executor.cpp
        test_range_map.cpp
        test_split_part.cpp)
