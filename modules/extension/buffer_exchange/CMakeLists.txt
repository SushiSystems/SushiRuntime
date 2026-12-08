# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME buffer_exchange TIER extension INTERNAL
    SOURCES
        buffer_exchange.cpp
        output_landing.cpp
        part_output_landing.cpp
        part_transfer_table.cpp
        shared_buffers.cpp
        whole_output_landing.cpp
    DEPENDS core handle machine transport wire
    PRIVATE_DEPENDS task)
