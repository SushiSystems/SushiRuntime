/**************************************************************************/
/* node_sender.cpp                                                        */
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
 * @file node_sender.cpp
 * @brief Defines NodeSender.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/node_sender.hpp>

#include <atomic>
#include <cstdint>

#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/node_placement.hpp>
#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/task/task_types.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/cluster_load/placement_decision.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>

#include <SushiRuntime/offload_coordination/current_handles.hpp>
#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>
#include <SushiRuntime/offload_coordination/producer_table.hpp>
#include <SushiRuntime/offload_coordination/task_description.hpp>
#include <SushiRuntime/offload_coordination/task_sender.hpp>

#include "dispatch_description.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        NodeSender::NodeSender(SharedBuffers& buffers,
                               const Internal::Graph::PlacementMemory& memory,
                               ProducerTable& producers, TaskSender& sender) noexcept
            : buffers_(buffers), memory_(memory), producers_(producers), sender_(sender)
        {

        }

        bool NodeSender::send(Internal::Graph::Node& node, const RunOnWorker& target,
                              CurrentHandles& handles)
        {
            static_assert(Wire::K_MAX_DISPATCH_PARAMETERS ==
                              Internal::Graph::TaskMetadata::K_MAX_PARAMS,
                          "a dispatch carries every parameter a node holds");

            // A node this machine cannot run stays here, where the run names the cause.
            const std::optional<std::size_t> device = device_of(node);
            if (!device.has_value())
                return false;

            // The attempt is the last write to the node before the pending table may own it.
            node.offload_state()->attempts.fetch_add(1, std::memory_order_relaxed);

            const SushiRuntime::span<const BufferHandle> inputs = handles.inputs();
            const SushiRuntime::span<BufferHandle> outputs = handles.outputs();
            buffers_.bump(outputs);

            thread_local Wire::TaskDispatchMessage message;
            const PeerID worker{static_cast<std::uint32_t>(target.worker_id)};
            const std::uint64_t task_id = sender_.allocate_task_id();
            message.task_id = task_id;
            message.device_index = static_cast<std::uint32_t>(target.device_index);
            const std::size_t parameters = used_parameter_count(node.metadata);
            write_description(node.metadata.op_id, node.metadata.name,
                              span<const std::uint64_t>(node.metadata.params, parameters),
                              message);
            message.inputs.assign(inputs.begin(), inputs.end());
            message.outputs.assign(outputs.begin(), outputs.end());

            // Recorded before the pending table can settle the task; a local rerun replaces it.
            producers_.record_remote(
                SushiRuntime::span<const BufferHandle>(outputs.data(), outputs.size()), &node,
                task_id, worker);

            const TaskSendStatus sent = sender_.send(
                message, OutgoingTask{node, worker, *device, target.deadline, std::nullopt});
            if (sent == TaskSendStatus::Queued)
                SR_LOG_DEBUG(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "task {} queued for worker {} device {}", task_id, worker.value,
                             target.device_index);
            return sent != TaskSendStatus::Refused;
        }

        std::optional<std::size_t> NodeSender::device_of(const Internal::Graph::Node& node) const
        {
            // The device of a node's first dispatch holds for every later step of it.
            if (node.locality_checked_ && node.cached_queue_index_ >= 0)
                return static_cast<std::size_t>(node.cached_queue_index_);
            const Result<std::size_t> placed = Internal::Graph::placement_of(node, memory_);
            return placed ? std::optional<std::size_t>(*placed) : std::nullopt;
        }
    } // namespace Distributed
} // namespace SushiRuntime
