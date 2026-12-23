# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE distributed
    SOURCES
        compile_distributed_log_category.cpp
        test_cluster.cpp
        test_distributed/test_attachment.cpp
        test_distributed/test_message_faults.cpp
        test_distributed/test_offload.cpp
        test_distributed/test_placement.cpp
        test_distributed/test_tcp_faults.cpp
        test_distributed/test_worker_loss.cpp
        test_registered_task/test_registered_task.cpp
        test_registered_task/test_nested_run_probe.cpp
        test_shared_secret.cpp
        test_tcp_transport/test_connecting_worker.cpp
        test_tcp_transport/test_tcp_transport.cpp
        test_tcp_transport/test_unproved_connections.cpp
        test_worker_agent/test_worker_agent.cpp
        test_worker_agent/test_worker_agent_step.cpp
        test_worker_agent/test_work_sharing.cpp
        test_worker_main.cpp
        test_worker_options_parser.cpp
    BENCHMARK_SOURCES
        benchmark_cluster.cpp
    DEVICE_SOURCES
        benchmark_cluster.cpp
        test_distributed/test_offload.cpp
        test_registered_task/test_nested_run_probe.cpp
        test_registered_task/test_registered_task.cpp
        test_worker_agent/test_work_sharing.cpp
        test_worker_agent/test_worker_agent.cpp)
