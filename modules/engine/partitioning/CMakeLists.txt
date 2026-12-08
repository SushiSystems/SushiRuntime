# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME partitioning TIER engine INTERNAL
    SOURCES
        assignment_hash.cpp
        energy_objective.cpp
        executor_link.cpp
        fill_plan.cpp
        floor_partitioner.cpp
        list_schedule.cpp
        list_scheduling_partitioner.cpp
        objective_for.cpp
        part_time_buckets.cpp
        partition_model.cpp
        partition_report_builder.cpp
        planned_homes.cpp
        pool_occupancy.cpp
        problem_hash.cpp
        range_max_tree.cpp
        speed_curve.cpp
        split_expansion.cpp
        split_sizing.cpp
        static_part_times.cpp
        step_simulation.cpp
        time_objective.cpp
    DEPENDS
        core
        handle
        machine
        report
        device_profile)
