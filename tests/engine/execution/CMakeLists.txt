# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE execution
    SOURCES
        compile_execution_log_category.cpp
        compile_host_reachable_memory.cpp
        compile_offload_host.cpp
        compile_part_kernel_host.cpp
        compile_remote_part_host.cpp
        test_chain_plan.cpp
        test_chain_replay.cpp
        test_chain_run.cpp
        test_chained_run_mark.cpp
        test_dropped_dispatches.cpp
        test_execution_engine.cpp
        test_host_step_plan.cpp
        test_host_step_run.cpp
        test_launch_budget.cpp
        test_run_failures.cpp
        test_run_marker.cpp
        test_run_observer_registry.cpp
        test_runtime_context.cpp
        test_runtime_settings.cpp
        test_scheduler_execution_engine.cpp
    BENCHMARK_SOURCES
        benchmark_runtime_context.cpp
        benchmark_scheduler_execution_engine.cpp
    DEVICE_SOURCES
        benchmark_runtime_context.cpp
        benchmark_scheduler_execution_engine.cpp
        test_chain_plan.cpp
        test_chain_replay.cpp
        test_chain_run.cpp
        test_execution_engine.cpp
        test_runtime_context.cpp
        test_scheduler_execution_engine.cpp)
