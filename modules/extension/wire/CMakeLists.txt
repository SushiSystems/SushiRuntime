# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME wire TIER extension INTERNAL
    SOURCES
        handshake_messages.cpp
        wire_frame.cpp
        wire_messages.cpp
        worker_registration.cpp
    DEPENDS core handle machine transport)
