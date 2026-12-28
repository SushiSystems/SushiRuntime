# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME execution TIER engine INTERNAL
    SYCL
    SOURCES
        chain_dag.cpp
        chain_plan.cpp
        chain_replay.cpp
        chain_run.cpp
        costed_lane_planner.cpp
        drift_watch.cpp
        every_edge_planner.cpp
        explicit_recorded_graph.cpp
        fixed_lane_planner.cpp
        host_execution_engine.cpp
        host_step_plan.cpp
        host_step_run.cpp
        idle_kernel.cpp
        lane_candidates.cpp
        lane_plan.cpp
        lane_race.cpp
        lane_schedule.cpp
        launch_budget.cpp
        ledger_node_costs.cpp
        node_recording.cpp
        probed_replay_costs.cpp
        queue_recorded_chain.cpp
        raced_steps.cpp
        recorded_captures.cpp
        recording_scope.cpp
        replay_executable.cpp
        replay_price.cpp
        runs_in_flight.cpp
        scheduler_execution_engine.cpp
        single_lane_planner.cpp
        runtime_coherence_parts.cpp
        runtime_context.cpp
        runtime_handle_parts.cpp
        runtime_memory_spaces.cpp
        runtime_partition_parts.cpp
        runtime_probe_kernels.cpp
        runtime_profile_measurement.cpp
        runtime_transfer_cost.cpp
        runtime_transfer_paths.cpp
        wave_node_costs.cpp
        window_words.cpp
    DEVICE_SOURCES
        idle_kernel.cpp
        probed_replay_costs.cpp
        runtime_probe_kernels.cpp
    DEPENDS
        core
        handle
        log
        topology
        memory
        device
        observability
        task
        scheduler
        graph
        report
        machine
        profile
        transfer
        coherence
    PRIVATE_DEPENDS log sycl placement region device_profile partitioning partition_session)
