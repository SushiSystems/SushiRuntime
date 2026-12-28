# harness_sources.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# Sets GRAPH_RUNTIMES_HARNESS_SOURCES to the harness's sources for this platform, by full path,
# for sr_graph_runtimes, the contenders' project and the comparison's tests.
set(GRAPH_RUNTIMES_HARNESS_SOURCES
    "${CMAKE_CURRENT_LIST_DIR}/benchmark_driver.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/csv_report.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/replay_choice.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/row_arguments.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/row_plan.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/run_options.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/sample_statistics.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/sleep_probe.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/workload.cpp"
    "${CMAKE_CURRENT_LIST_DIR}/workload_oracles.cpp")
if(WIN32)
    set(graph_runtimes_machine_facts machine_facts_windows.cpp)
else()
    set(graph_runtimes_machine_facts machine_facts_linux.cpp)
endif()
list(APPEND GRAPH_RUNTIMES_HARNESS_SOURCES
     "${CMAKE_CURRENT_LIST_DIR}/${graph_runtimes_machine_facts}")
# The report's header names the configuration the program it is compiled into was built in.
set_source_files_properties("${CMAKE_CURRENT_LIST_DIR}/csv_report.cpp" PROPERTIES
    COMPILE_DEFINITIONS "GRAPH_RUNTIMES_BUILD_TYPE=\"$<CONFIG>\"")
