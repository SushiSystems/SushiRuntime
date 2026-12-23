# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME in_process_transport TIER extension
    SOURCES
        endpoint_registry.cpp
        frame_faults.cpp
        in_process_endpoint.cpp
        in_process_fabric.cpp
        in_process_transport.cpp
        master_search.cpp
        transport_drives.cpp
    DEPENDS core log transport
    PRIVATE_DEPENDS wire frame_transport)
