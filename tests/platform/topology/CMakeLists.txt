# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE topology
    SOURCES
        compile_device_enumerator.cpp
        compile_device_key_source.cpp
        compile_kernel_support.cpp
        compile_numa_reader.cpp
        compile_topology_log_category.cpp
        test_affinity.cpp
        test_device_key_assigner.cpp
        test_host_topology.cpp
        test_host_identity.cpp
        test_hw_discovery.cpp
        test_hwloc_numa_reader.cpp
        test_hwloc_topology_provider.cpp
        test_in_memory_device_enumerator.cpp
        test_in_memory_kernel_support.cpp
        test_in_memory_numa_reader.cpp
        test_in_memory_topology_provider.cpp
        test_matrix_distance_model.cpp
        test_numa_mapper.cpp
        test_ordinal_device_key_source.cpp
        test_pci_device_key_source.cpp
        test_physical_card_selector.cpp
        test_remapping_topology_provider.cpp
        test_sycl_device_enumerator.cpp
        test_sycl_kernel_support.cpp
        test_topology_provider.cpp
        test_topology_view.cpp
        test_uuid_device_key_source.cpp
    DEVICE_SOURCES test_sycl_kernel_support.cpp)
