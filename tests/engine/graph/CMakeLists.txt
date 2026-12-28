# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE graph
    SOURCES
        compile_graph_log_category.cpp
        compile_refreshable_steps.cpp
        test_chain_plan.cpp
        test_compiled_graph.cpp
        test_recorded_steps.cpp
        test_replay_payback.cpp
        test_replay_recordings.cpp
        test_single_device_check.cpp
        test_task_graph.cpp)
