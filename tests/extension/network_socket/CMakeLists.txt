# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE network_socket
    SOURCES
        compile_native_socket_handle.cpp
        compile_network_socket_log_category.cpp
        test_listener.cpp
        test_socket.cpp
        test_socket_option.cpp
        test_socket_result.cpp
        test_socket_wait.cpp)
