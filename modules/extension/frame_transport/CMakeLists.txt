# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME frame_transport TIER extension INTERNAL
    SOURCES
        connect_schedule.cpp
        guarded_events.cpp
        outbox.cpp
    DEPENDS core log transport wire)
