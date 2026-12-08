# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME partition_session TIER engine INTERNAL
    SYCL
    SOURCES
        graph_partition_problem.cpp
        journal_plan_source.cpp
        journal_replay.cpp
        live_plan_source.cpp
        part_delivery.cpp
        partition_apply.cpp
        partition_ledger.cpp
        partition_session.cpp
        partition_sessions.cpp
        placement_journal.cpp
        profile_store.cpp
        rebalance_decision.cpp
        transfer_path_tally.cpp
    DEPENDS
        core
        handle
        log
        memory
        report
        task
        device_profile
        partitioning
    PRIVATE_DEPENDS
        coherence
        machine)
