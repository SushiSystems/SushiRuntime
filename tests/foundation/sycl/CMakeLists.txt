# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE sycl
    SOURCES
        compile_external_memory_extension.cpp
        compile_kernel_id_extension.cpp
        compile_peer_access_extension.cpp
        test_backend_name.cpp
        test_error_translation.cpp
        test_event_wait.cpp
        test_host_join.cpp
        test_queue_marker.cpp
        test_sycl_compat.cpp
        test_toolchain_version.cpp
    BENCHMARK_SOURCES
        benchmark_event_wait.cpp
    DEVICE_SOURCES
        benchmark_event_wait.cpp)
