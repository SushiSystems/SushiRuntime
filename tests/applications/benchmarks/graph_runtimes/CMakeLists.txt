# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# The tests of the graph runtime comparison build one program, sr_graph_runtimes_tests, with the
# units they test: the harness, SushiRuntime's side, and the contenders' catalog, which needs no
# CUDA. The runners run their kernels on the CPU device.
set(comparison_root "${PROJECT_SOURCE_DIR}/applications/benchmarks/graph_runtimes")
include("${comparison_root}/harness/harness_sources.cmake")
set(comparison_device_sources
    "${comparison_root}/sushiruntime/chain_recording.cpp"
    "${comparison_root}/sushiruntime/fan_out_runner.cpp"
    "${comparison_root}/sushiruntime/pipeline_runner.cpp"
    "${comparison_root}/sushiruntime/wavefront_runner.cpp")
sushiruntime_add_test_program(NAME sr_graph_runtimes_tests MODULE graph_runtimes
    SOURCES
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_benchmark_driver.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_call_shape.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_csv_report.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_machine_facts.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_memory_kind.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_rebuild_variant.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_recording_facts.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_replay_choice.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_row_arguments.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_row_plan.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_run_options.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_runner_case.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_sample_statistics.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_sleep_probe.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_workload.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_workload_oracles.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_workload_runner.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/harness/test_workload_table.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sushiruntime/test_chain_recording.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sushiruntime/test_graph_session.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sushiruntime/test_runtime_path.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sushiruntime/test_sushiruntime_catalog.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/sushiruntime/test_workload_runners.cpp"
        "${CMAKE_CURRENT_SOURCE_DIR}/contenders/common/test_contender_catalog.cpp"
        ${GRAPH_RUNTIMES_HARNESS_SOURCES}
        "${comparison_root}/contenders/common/contender_catalog.cpp"
        "${comparison_root}/sushiruntime/chain_runner.cpp"
        "${comparison_root}/sushiruntime/graph_session.cpp"
        "${comparison_root}/sushiruntime/handed_runner.cpp"
        "${comparison_root}/sushiruntime/rebuild_runner.cpp"
        "${comparison_root}/sushiruntime/record_runner.cpp"
        "${comparison_root}/sushiruntime/sushiruntime_catalog.cpp"
        ${comparison_device_sources}
    DEVICE_SOURCES ${comparison_device_sources})
target_include_directories(sr_graph_runtimes_tests PRIVATE
    "${comparison_root}/harness"
    "${comparison_root}/sushiruntime"
    "${comparison_root}/contenders/common")
if(WIN32)
    target_link_libraries(sr_graph_runtimes_tests PRIVATE advapi32)
endif()
