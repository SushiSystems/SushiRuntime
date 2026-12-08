# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME scheduler TIER engine INTERNAL
    SYCL
    SOURCES
        dispatch_placement.cpp
        dispatch_queue_selection.cpp
        dispatch_record.cpp
        event_polling.cpp
        executor_rounds.cpp
        failure_naming.cpp
        host_node_run.cpp
        split_node_run.cpp
        offload_return.cpp
        part_ledger.cpp
        pending_work.cpp
        run_state.cpp
        steal_order.cpp
        submit_funnel.cpp
        submit_funnels.cpp
        task_scheduler.cpp
        worker_pool_sizing.cpp
        worker_rounds.cpp
        worker_threads.cpp
    DEPENDS core handle log sycl task machine report profile
    PRIVATE_DEPENDS observability topology memory device work_stealing
    PUBLIC_EXTERNAL SushiLog::text)
