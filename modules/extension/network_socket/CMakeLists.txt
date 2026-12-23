# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME network_socket TIER extension INTERNAL
    SOURCES
        listener.cpp
        send_delay.cpp
        socket.cpp
        socket_address.cpp
        socket_failure.cpp
        socket_option.cpp
        socket_platform_posix.cpp
        socket_platform_windows.cpp
        socket_result.cpp
        socket_wait.cpp
    DEPENDS core log transport
    EXTERNAL "$<$<PLATFORM_ID:Windows>:ws2_32>")
