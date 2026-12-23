# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME buffer_exchange TIER extension INTERNAL
    SOURCES
        block_output.cpp
        buffer_exchange.cpp
        copy_blocks.cpp
        held_output.cpp
        output_progress.cpp
        output_route.cpp
        pull_source.cpp
        pulled_bytes.cpp
        shared_buffers.cpp
        task_route.cpp
        task_routes.cpp
    DEPENDS core handle log machine transport wire
    PRIVATE_DEPENDS memory task)
