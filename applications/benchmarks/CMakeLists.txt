# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

cmake_minimum_required(VERSION 3.29)

# One folder per scenario benchmark, each listed in README.md.
add_subdirectory(graph_runtimes)
if(SR_ENABLE_DISTRIBUTED)
    add_subdirectory(cluster_transfer)
endif()
