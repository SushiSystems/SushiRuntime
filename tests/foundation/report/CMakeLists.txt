# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE report
    SOURCES
        compile_clock_pairing.cpp
        compile_dispatch_width.cpp
        compile_layer_steps.cpp
        compile_transfer_observer.cpp
        test_drop_counts.cpp
        test_node_event_record.cpp
        test_node_table.cpp
        test_partition_report.cpp
        test_recording_observer.cpp
        test_replay_statistics.cpp
        test_run_observer.cpp
        test_run_report.cpp)
