/**************************************************************************/
/* split_node_run.cpp                                                     */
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
 * @file split_node_run.cpp
 * @brief Implements run_split_node().
 * @author Mustafa Garip
 * @see modules/engine/scheduler/README.md
 */

#include "split_node_run.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/observability/steady_time.hpp>
#include <SushiRuntime/task/join_device.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/placed_split.hpp>
#include <SushiRuntime/task/queue_part_runner.hpp>
#include <SushiRuntime/task/routed_part_runner.hpp>
#include <SushiRuntime/task/split_dispatch.hpp>

namespace SushiRuntime
{
    namespace Internal::Scheduler
    {
        namespace
        {
            /** @brief Returns InvalidArgument when @p node cannot run its parts: no declared split or no part kernels. */
            [[nodiscard]] Result<void> check_runnable(const Internal::Graph::Node& node, const PartKernels* kernels)
            {
                const Internal::Graph::PlacedSplit& placed = *node.placed_split;
                if (node.declared_split == nullptr)
                    return make_error(Error{ErrorCode::InvalidArgument,
                                            std::string("node ") + node.name() + " was cut into " + std::to_string(placed.parts.size()) +
                                                " parts but declares no split to run them; declare one with its operation."});
                if (kernels == nullptr)
                    return make_error(Error{ErrorCode::InvalidArgument,
                                            std::string("node ") + node.name() + " was cut into " + std::to_string(placed.parts.size()) +
                                                " parts but the runtime has no part kernels installed; install them with "
                                                "AdvancedControls::install_part_kernels()."});
                return {};
            }
        } // namespace

        Result<sycl::event> run_split_node(Internal::Graph::Node& node, Internal::Device::DeviceQueueSet& devices,
                                           const PartKernels* kernels, Internal::Graph::PartRunner* remote,
                                           bool profiling)
        {
            const Result<void> runnable = check_runnable(node, kernels);
            if (!runnable)
                return make_error(runnable.error());
            const Internal::Graph::PlacedSplit& placed = *node.placed_split;

            // Every part is started before any completes; each depends only on the node's input events.
            const span<const Internal::Graph::SplitDispatchPart> parts(placed.parts.data(), placed.parts.size());
            const std::vector<sycl::event> dependencies = node.sycl_deps.to_vector();
            Internal::Graph::QueuePartRunner local(
                *kernels, [&devices](std::size_t device) -> sycl::queue& { return devices.queue(device); });
            Internal::Graph::RoutedPartRunner runner(local, remote);
            // The polled event is one share; a part a worker runs adds its own before it is sent.
            node.split_progress.open();
            // A profiled run keeps each part's event and submit time for the part record written at the reap.
            Internal::Graph::PartSubmissions submitted;
            if (profiling)
                submitted.steady_now = &Internal::Observability::steady_now_ns;
            Result<sycl::event> dispatched = Internal::Graph::dispatch_split(
                *node.declared_split, parts, span<const sycl::event>(dependencies.data(), dependencies.size()),
                node.kernel_pointers(), runner, placed.stage, profiling ? &submitted : nullptr, &node);
            node.submitted_parts = std::move(submitted.parts);
            return dispatched;
        }

        Result<sycl::event> rerun_split_part(Internal::Graph::Node& node, Internal::Device::DeviceQueueSet& devices,
                                             const PartKernels* kernels, std::size_t part)
        {
            const Result<void> runnable = check_runnable(node, kernels);
            if (!runnable)
                return make_error(runnable.error());
            const Internal::Graph::PlacedSplit& placed = *node.placed_split;
            const std::optional<std::size_t> device = Internal::Graph::join_device_of(node);
            if (part >= placed.parts.size() || !device)
                return make_error(Error{ErrorCode::InvalidArgument,
                                        std::string("part ") + std::to_string(part) + " of node " + node.name() +
                                            " was given back by a worker, but the node has no such part or no device "
                                            "of this machine its parts join on."});
            const NodeSplit& split = *node.declared_split;
            const std::vector<sycl::event> dependencies = node.sycl_deps.to_vector();
            Internal::Graph::QueuePartRunner local(
                *kernels, [&devices](std::size_t index) -> sycl::queue& { return devices.queue(index); });
            Result<Internal::Graph::PartStart> started = local.run(Internal::Graph::PartOrder{
                PartExecutor(LocalQueue{*device}), split.operation,
                span<const std::uint64_t>(split.parameters.data(), split.parameters.size()), placed.parts[part].part,
                span<const sycl::event>(dependencies.data(), dependencies.size()), node.kernel_pointers(), &node});
            if (!started)
                return make_error(std::move(started.error()));
            return *started.value().event();
        }
    } // namespace Internal::Scheduler
} // namespace SushiRuntime
