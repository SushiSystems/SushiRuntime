# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# The tests of the cluster_transfer benchmark build one program, sr_cluster_transfer_tests, with
# the units of the benchmark's master.
set(benchmark_root "${PROJECT_SOURCE_DIR}/applications/benchmarks/cluster_transfer")
set(device_sources
    "${benchmark_root}/transfer_case.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_increment_kernel.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/test_transfer_case.cpp")
sushiruntime_add_test_program(NAME sr_cluster_transfer_tests MODULE cluster_transfer
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/test_result_sheet.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/test_run_options.cpp"
        "${benchmark_root}/result_sheet.cpp"
        "${benchmark_root}/run_options.cpp"
        ${device_sources}
    DEVICE_SOURCES ${device_sources})
target_include_directories(sr_cluster_transfer_tests PRIVATE "${benchmark_root}")
