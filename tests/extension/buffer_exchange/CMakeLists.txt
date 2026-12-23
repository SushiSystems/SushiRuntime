# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE buffer_exchange
    SOURCES
        compile_buffer_exchange_log_category.cpp
        compile_chunk_status.cpp
        compile_copy_block_limits.cpp
        compile_task_end.cpp
        test_buffer_exchange/test_buffer_exchange.cpp
        test_buffer_exchange/test_copy_blocks.cpp
        test_buffer_exchange/test_part_transfers.cpp
        test_buffer_exchange/test_task_end.cpp
        test_buffer_exchange/test_task_instances.cpp
        test_buffer_exchange/test_updated_buffers.cpp
        test_shared_buffers.cpp
        test_task_transfers.cpp)
