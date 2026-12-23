# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE frame_transport
    SOURCES
        compile_frame_transport_log_category.cpp
        test_connect_schedule.cpp
        test_control_frame.cpp
        test_frame_sending.cpp
        test_guarded_events.cpp
        test_logged_attempt.cpp
        test_outbox.cpp)
