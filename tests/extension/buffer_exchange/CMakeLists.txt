# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE buffer_exchange
    SOURCES
        compile_output_landing.cpp
        test_buffer_exchange.cpp
        test_part_output_landing.cpp
        test_shared_buffers.cpp)
