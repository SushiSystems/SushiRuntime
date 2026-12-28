# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE execution
    SOURCES
        compile_execution_log_category.cpp
        compile_host_reachable_memory.cpp
        compile_lane_planner.cpp
        compile_node_cost_source.cpp
        compile_offload_host.cpp
        compile_part_kernel_host.cpp
        compile_remote_part_host.cpp
        compile_replay_cost_source.cpp
        compile_replay_costs.cpp
        test_chain_dag.cpp
        test_chain_plan.cpp
        test_chain_replay.cpp
        test_chain_run.cpp
        test_chained_run_mark.cpp
        test_costed_lane_planner.cpp
        test_drift_watch.cpp
        test_dropped_dispatches.cpp
        test_every_edge_planner.cpp
        test_execution_engine.cpp
        test_fixed_lane_planner.cpp
        test_host_step_plan.cpp
        test_host_step_run.cpp
        test_lane_plan.cpp
        test_lane_race.cpp
        test_launch_budget.cpp
        test_ledger_node_costs.cpp
        test_raced_steps.cpp
        test_replay_price.cpp
        test_run_failures.cpp
        test_run_marker.cpp
        test_run_observer_registry.cpp
        test_runs_in_flight.cpp
        test_runtime_context.cpp
        test_runtime_settings.cpp
        test_scheduler_execution_engine.cpp
        test_single_lane_planner.cpp
        test_stated_node_costs.cpp
        test_wave_node_costs.cpp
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
