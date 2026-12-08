# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME worker_types TIER extension
    SYCL
    SOURCES
        kernel_registry.cpp
    DEPENDS core api handle machine
    PRIVATE_DEPENDS log
    EXTERNAL SushiLog::text)
