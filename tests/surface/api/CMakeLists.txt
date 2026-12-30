# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE api
    SOURCES
        compile_api_log_category.cpp
        compile_sushiruntime.cpp
        compile_sushiruntime_testing.cpp
        data/test_buffer.cpp
        data/test_buffer_storage.cpp
        data/test_device_index.cpp
        data/test_host_access_guard.cpp
        data/test_planned_storage.cpp
        data/test_request_checks.cpp
        data/test_residency.cpp
        data/test_alias_storage.cpp
        data/test_stated_storage.cpp
        data/test_state.cpp
        detail/compile_late_controls.cpp
        detail/compile_node_description.cpp
        detail/compile_node_spec.cpp
        detail/compile_plan.cpp
        detail/compile_recorded_nodes.cpp
        detail/compile_step_machinery.cpp
        detail/test_assertion_logging.cpp
        detail/test_bound_pointers.cpp
        detail/test_before_step_hooks.cpp
        detail/test_callable_checks.cpp
        detail/test_callable_traits.cpp
        detail/test_device_fault.cpp
        detail/test_device_pass.cpp
        detail/test_dotted_name.cpp
        detail/test_dropped_outcome.cpp
        detail/test_emit_captured.cpp
        detail/test_emit_device_sized.cpp
        detail/test_emit_dynamic.cpp
        detail/test_emit_host.cpp
        detail/test_emit_late_count_resolver.cpp
        detail/test_emit_launch.cpp
        detail/test_emit_state.cpp
        detail/test_emit_task.cpp
        detail/test_emit_tracked.cpp
        detail/test_emit_untracked.cpp
        detail/test_graph_id.cpp
        detail/test_handle_access.cpp
        detail/test_late_count_resolution.cpp
        detail/test_late_window.cpp
        detail/test_local_rule_device.cpp
        detail/test_node_stamp.cpp
        detail/test_step_machinery.cpp
        detail/test_step_run.cpp
        graph/plumbing/test_builder_surface.cpp
        graph/plumbing/test_plan_cache/test_plan_cache.cpp
        graph/plumbing/test_plan_cache/test_copy_plan_replay.cpp
        graph/plumbing/test_plan_cache/test_plan_reuse.cpp
        graph/plumbing/test_region_composer/test_region_composer.cpp
        graph/plumbing/test_region_composer/test_cross_vendor_copy.cpp
        graph/plumbing/test_region_composer/test_copy_plan_replay.cpp
        graph/plumbing/test_region_composer/test_graph_partition.cpp
        graph/plumbing/test_region_composer/test_partition_hardware.cpp
        graph/plumbing/test_step_driver/test_step_driver.cpp
        graph/test_access.cpp
        graph/test_batch_run_handle.cpp
        graph/test_bound_operands.cpp
        graph/test_device_sized.cpp
        graph/test_dispatch_device.cpp
        graph/test_dispatch_events.cpp
        graph/test_dynamic_graph/test_dynamic_graph_regions.cpp
        graph/test_dynamic_graph/test_dynamic_graph_node_events.cpp
        graph/test_dynamic_graph/test_dynamic_graph_placement.cpp
        graph/test_dynamic_graph/test_dynamic_graph_world.cpp
        graph/test_graph.cpp
        graph/test_dynamic_graph/test_layer_equivalence.cpp
        graph/test_node_options.cpp
        graph/test_plan_view.cpp
        graph/test_recorder/test_recorder_ordered_task.cpp
        graph/test_recorder/test_recorder_parameter_limit.cpp
        graph/test_recorder/test_recorder_placement.cpp
        graph/test_recorder/test_recorder_scratch.cpp
        graph/test_recorder/test_recorder_semantics.cpp
        graph/test_region.cpp
        graph/plumbing/test_step_driver/test_concurrent_replay.cpp
        graph/plumbing/test_step_driver/test_replay.cpp
        graph/plumbing/test_step_driver/test_run_placement.cpp
        graph/test_recorder/test_registration_index.cpp
        graph/test_recorder/test_rule_registration.cpp
        graph/test_run_batch/test_batch_layers.cpp
        graph/test_run_batch/test_run_batch.cpp
        graph/test_run_handle.cpp
        interop/test_host_export.cpp
        interop/test_interop.cpp
        launch/test_extent.cpp
        launch/test_nd_range.cpp
        runtime/test_advanced_controls.cpp
        runtime/test_errors.cpp
        runtime/test_host_runtime_config.cpp
        runtime/test_placement_scope.cpp
        runtime/test_runtime.cpp
        runtime/test_runtime_config.cpp
        runtime/test_sycl_toolchain.cpp
        test_fluent.cpp
        vocabulary/test_captures.cpp
        vocabulary/test_coupled.cpp
        vocabulary/test_dependencies.cpp
        vocabulary/test_dynamic.cpp
        vocabulary/test_late_count.cpp
        vocabulary/test_placement.cpp
    BENCHMARK_SOURCES
        graph/benchmark_dynamic_graph.cpp
        graph/benchmark_graph.cpp
        graph/benchmark_plan_cycle.cpp
    DEVICE_SOURCES
        data/test_buffer.cpp
        data/test_host_access_guard.cpp
        data/test_state.cpp
        detail/test_bound_pointers.cpp
        detail/test_emit_captured.cpp
        detail/test_emit_device_sized.cpp
        detail/test_emit_dynamic.cpp
        detail/test_emit_late_count_resolver.cpp
        detail/test_emit_launch.cpp
        detail/test_emit_state.cpp
        detail/test_emit_task.cpp
        detail/test_emit_tracked.cpp
        detail/test_emit_untracked.cpp
        detail/test_node_stamp.cpp
        graph/benchmark_dynamic_graph.cpp
        graph/benchmark_graph.cpp
        graph/benchmark_plan_cycle.cpp
        graph/plumbing/test_builder_surface.cpp
        graph/plumbing/test_plan_cache/test_plan_cache.cpp
        graph/plumbing/test_plan_cache/test_copy_plan_replay.cpp
        graph/plumbing/test_plan_cache/test_plan_reuse.cpp
        graph/plumbing/test_region_composer/test_cross_vendor_copy.cpp
        graph/plumbing/test_region_composer/test_copy_plan_replay.cpp
        graph/plumbing/test_region_composer/test_graph_partition.cpp
        graph/plumbing/test_region_composer/test_partition_hardware.cpp
        graph/plumbing/test_step_driver/test_step_driver.cpp
        graph/test_device_sized.cpp
        graph/test_dispatch_device.cpp
        graph/test_dispatch_events.cpp
        graph/test_dynamic_graph/test_dynamic_graph_regions.cpp
        graph/test_dynamic_graph/test_dynamic_graph_node_events.cpp
        graph/test_dynamic_graph/test_dynamic_graph_world.cpp
        graph/test_graph.cpp
        graph/test_dynamic_graph/test_layer_equivalence.cpp
        graph/test_node_options.cpp
        graph/test_plan_view.cpp
        graph/test_recorder/test_recorder_parameter_limit.cpp
        graph/test_recorder/test_recorder_placement.cpp
        graph/test_recorder/test_recorder_scratch.cpp
        graph/test_recorder/test_recorder_semantics.cpp
        graph/test_region.cpp
        graph/plumbing/test_step_driver/test_concurrent_replay.cpp
        graph/plumbing/test_step_driver/test_replay.cpp
        graph/plumbing/test_step_driver/test_run_placement.cpp
        graph/test_recorder/test_registration_index.cpp
        graph/test_recorder/test_rule_registration.cpp
        graph/test_run_batch/test_batch_layers.cpp
        graph/test_run_batch/test_run_batch.cpp
        graph/test_run_handle.cpp
        interop/test_host_export.cpp
        interop/test_interop.cpp
        runtime/test_advanced_controls.cpp
        runtime/test_errors.cpp
        runtime/test_host_runtime_config.cpp
        runtime/test_runtime.cpp
        runtime/test_runtime_config.cpp
        test_fluent.cpp
        vocabulary/test_dynamic.cpp
        vocabulary/test_late_count.cpp)

# test_device_pass.cpp states whether the build gives its unit -fsycl. A toolchain that works per
# source (intel-llvm, with its headers found) leaves the unit out of DEVICE_SOURCES without it; any
# other gives the whole target the device pass.
sushi_sycl_per_source(sr_per_source)
if(sr_per_source)
    set(sr_unit_compiled_with_fsycl 0)
else()
    set(sr_unit_compiled_with_fsycl 1)
endif()
set_source_files_properties(
    detail/test_device_pass.cpp
    PROPERTIES COMPILE_DEFINITIONS SR_TEST_UNIT_COMPILED_WITH_FSYCL=${sr_unit_compiled_with_fsycl})

# Its own program: the test replaces the global operator new to count allocations, and a
# replacement is program-wide. Linked into another program it would count that program's
# allocations too and displace a sanitizer's own operator new.
sushiruntime_add_test_program(
    NAME sr_api_allocation_tests MODULE api
    SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/test_sushiruntime.cpp"
    DEVICE_SOURCES "${CMAKE_CURRENT_SOURCE_DIR}/test_sushiruntime.cpp")
