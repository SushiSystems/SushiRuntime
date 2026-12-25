/**************************************************************************/
/* sushiruntime.hpp                                                       */
/**************************************************************************/
/*                          This file is part of:                         */
/*                              SushiRuntime                              */
/*              https://github.com/SushiSystems/SushiRuntime              */
/*                         https://sushisystems.io                        */
/**************************************************************************/
/* Copyright (c) 2026-present Mustafa Garip & Sushi Systems               */
/*                                                                        */
/* Licensed under the Apache License, Version 2.0 (the "License"); you    */
/* may not use this file except in compliance with the License. You may   */
/* obtain a copy of the License at                                        */
/*                                                                        */
/*     https://www.apache.org/licenses/LICENSE-2.0                        */
/*                                                                        */
/* Unless required by applicable law or agreed to in writing, software    */
/* distributed under the License is distributed on an "AS IS" BASIS,      */
/* WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or        */
/* implied. See the License for the specific language governing           */
/* permissions and limitations under the License.                         */
/**************************************************************************/

/**
 * @file sushiruntime.hpp
 * @brief Includes the fluent API and the core vocabulary a consumer of SushiRuntime writes.
 * @author Mustafa Garip
 * @see modules/surface/api/README.md
 */

#pragma once

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/device_index.hpp>
#include <SushiRuntime/api/data/residency.hpp>
#include <SushiRuntime/api/data/state.hpp>
#include <SushiRuntime/api/graph/access.hpp>
#include <SushiRuntime/api/graph/batch_run_handle.hpp>
#include <SushiRuntime/api/graph/bound_operands.hpp>
#include <SushiRuntime/api/graph/device_sized.hpp>
#include <SushiRuntime/api/graph/dispatch_device.hpp>
#include <SushiRuntime/api/graph/dispatch_events.hpp>
#include <SushiRuntime/api/graph/dynamic_graph.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/api/graph/plan_view.hpp>
#include <SushiRuntime/api/graph/recorder.hpp>
#include <SushiRuntime/api/graph/region.hpp>
#include <SushiRuntime/api/graph/run_batch.hpp>
#include <SushiRuntime/api/graph/run_handle.hpp>
#include <SushiRuntime/api/interop/host_export.hpp>
#include <SushiRuntime/api/interop/interop.hpp>
#include <SushiRuntime/api/launch/extent.hpp>
#include <SushiRuntime/api/launch/nd_range.hpp>
#include <SushiRuntime/api/runtime/advanced_controls.hpp>
#include <SushiRuntime/api/runtime/errors.hpp>
#include <SushiRuntime/api/runtime/host_runtime_config.hpp>
#include <SushiRuntime/api/runtime/placement_scope.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/runtime/runtime_config.hpp>
#include <SushiRuntime/api/runtime/sycl_toolchain.hpp>
#include <SushiRuntime/api/vocabulary/captures.hpp>
#include <SushiRuntime/api/vocabulary/coupled.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>
#include <SushiRuntime/api/vocabulary/dynamic.hpp>
#include <SushiRuntime/api/vocabulary/late_count.hpp>
#include <SushiRuntime/api/vocabulary/placement.hpp>
#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/capture_fingerprint.hpp>
#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/determinism.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/executor.hpp>
#include <SushiRuntime/core/node_cost.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/operation_kind.hpp>
#include <SushiRuntime/core/placement_class.hpp>
#include <SushiRuntime/core/ref_counted.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/seeded_executor.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/core/thread_pool_executor.hpp>
#include <SushiRuntime/core/version.hpp>
#include <SushiRuntime/core/work_sharing.hpp>
