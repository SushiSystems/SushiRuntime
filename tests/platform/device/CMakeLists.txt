# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE device
    SOURCES
        compile_device_descriptor.cpp
        compile_device_log_category.cpp
        test_device_memory_probe.cpp
        test_device_queue_set.cpp
        test_equal_groups.cpp
        test_in_memory_queue_factory.cpp
        test_integrated_device.cpp
        test_numa_route_table.cpp
        test_platform_contexts.cpp
        test_queue_factory.cpp
        test_queue_flavour.cpp
        test_sycl_queue_factory.cpp
    DEVICE_SOURCES
        test_device_queue_set.cpp)
