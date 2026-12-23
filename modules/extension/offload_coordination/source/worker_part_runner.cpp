/**************************************************************************/
/* worker_part_runner.cpp                                                 */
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
 * @file worker_part_runner.cpp
 * @brief Defines WorkerPartRunner.
 * @see modules/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/offload_coordination/worker_part_runner.hpp>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/task/join_device.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>

#include <SushiRuntime/offload_coordination/device_pick.hpp>
#include <SushiRuntime/offload_coordination/node_return.hpp>
#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>
#include <SushiRuntime/offload_coordination/task_sender.hpp>

#include "dispatch_description.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns the index of @p part among the node's placed parts, or nothing. */
            [[nodiscard]] std::optional<std::size_t>
            part_index_of(const Internal::Graph::Node& node, const SplitPart& part) noexcept
            {
                if (node.placed_split == nullptr)
                    return std::nullopt;
                const std::vector<Internal::Graph::SplitDispatchPart>& parts =
                    node.placed_split->parts;
                for (std::size_t index = 0; index < parts.size(); ++index)
                {
                    if (parts[index].part.begin == part.begin && parts[index].part.end == part.end)
                        return index;
                }
                return std::nullopt;
            }

            /**
             * @brief Returns the map of the operand at @p position, or null when @p maps has none.
             */
            [[nodiscard]] const OperandMap* map_of(const std::vector<OperandMap>& maps,
                                                   std::size_t position) noexcept
            {
                const auto found = std::find_if(maps.begin(), maps.end(),
                                                [position](const OperandMap& map)
                                                {
                                                    return map.operand == position;
                                                });
                return found == maps.end() ? nullptr : &*found;
            }

            /**
             * @brief Adds each buffer of @p updated the inputs do not name yet, after every other
             *        input.
             */
            void add_updated(const std::vector<BufferHandle>& updated,
                             std::vector<BufferHandle>& inputs)
            {
                for (const BufferHandle& buffer : updated)
                {
                    const bool is_named = std::any_of(inputs.begin(), inputs.end(),
                                                      [&buffer](const BufferHandle& input)
                                                      {
                                                          return input.id == buffer.id;
                                                      });
                    if (!is_named)
                        inputs.push_back(buffer);
                }
            }

            /**
             * @brief Fills the operands of a part's dispatch: each operand the split writes is an
             *        output with the runs the part writes, every other one an input, in operand
             *        order; an operand the split reads and writes is an input too, after the
             *        others.
             * @return False when a node has no pointers or an operand is not a shared buffer.
             */
            [[nodiscard]] bool fill_operands(const SharedBuffers& buffers,
                                             Internal::Graph::Node& node, const NodeSplit& split,
                                             const SplitPart& part,
                                             Wire::TaskDispatchMessage& message)
            {
                const Internal::Graph::KernelPointers* pointers = node.kernel_pointers();
                if (pointers == nullptr)
                    return false;
                std::vector<BufferHandle> updated;
                for (std::size_t position = 0; position < pointers->size(); ++position)
                {
                    const std::optional<BufferHandle> handle =
                        buffers.lookup(pointers->handle_of(position));
                    if (!handle)
                        return false;
                    const OperandMap* written = map_of(split.writes, position);
                    if (written == nullptr)
                    {
                        message.inputs.push_back(*handle);
                        continue;
                    }
                    message.outputs.push_back(*handle);
                    message.part_outputs.push_back(Wire::PartOutput{
                        static_cast<std::uint32_t>(position), written->map.region_of(part)});
                    if (map_of(split.reads, position) != nullptr)
                        updated.push_back(*handle);
                }
                add_updated(updated, message.inputs);
                return true;
            }
        } // namespace

        WorkerPartRunner::WorkerPartRunner(const SharedBuffers& buffers,
                                           WorkerDirectory& directory, TaskSender& sender,
                                           NodeReturn& returned) noexcept
            : buffers_(buffers), directory_(directory), sender_(sender), returned_(returned)
        {

        }

        void WorkerPartRunner::bind(Internal::Graph::PartSink& sink)
        {
            end_.bind(sink);
        }

        Internal::Graph::PartSink* WorkerPartRunner::sink() const noexcept
        {
            return end_.sink();
        }

        std::uint64_t WorkerPartRunner::sent() const noexcept
        {
            return sent_.load(std::memory_order_relaxed);
        }

        Result<void> WorkerPartRunner::reaches(const PartExecutor& executor) const
        {
            if (executor.worker() != nullptr)
                return {};
            return make_error(Error{ErrorCode::InvalidArgument,
                                    "the runner of workers' parts was handed a part on a queue of "
                                    "this machine."});
        }

        Result<Internal::Graph::PartStart>
        WorkerPartRunner::run(const Internal::Graph::PartOrder& order)
        {
            Internal::Graph::PartSink* const sink = this->sink();
            const WorkerDevice* remote = order.executor.worker();
            Internal::Graph::Node* const node = order.node;
            if (sink == nullptr || remote == nullptr || node == nullptr ||
                node->declared_split == nullptr)
                return make_error(Error{ErrorCode::InvalidArgument,
                                        "a part was handed to the runner of workers' parts with no "
                                        "node, no split, no worker device or before a sink was "
                                        "bound; run it through a scheduler."});
            const std::optional<std::size_t> index = part_index_of(*node, order.part);
            if (!index)
                return make_error(Error{ErrorCode::InvalidArgument,
                                        std::string("node ") + node->name() +
                                            " was handed a part it was not cut into."});

            // The share and the reference exist before anything can end the part.
            node->add_ref();
            node->split_progress.add_remote();

            const std::optional<std::size_t> device = pick_by_device(directory_, *remote);
            if (device && dispatch(order, *index, *device))
                return Internal::Graph::PartStart::counted();

            if (device)
                returned_.return_slot(PeerID{remote->worker});
            SR_LOG_DEBUG(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                         "part {} of node {} did not go to worker {}; it runs on this machine",
                         *index, node->name(), remote->worker);
            sink->rerun_part(*node, *index);
            return Internal::Graph::PartStart::counted();
        }

        bool WorkerPartRunner::dispatch(const Internal::Graph::PartOrder& order,
                                        std::size_t index, std::size_t device)
        {
            static_assert(Wire::K_MAX_PART_DISPATCH_PARAMETERS == K_MAX_SPLIT_PARAMETERS,
                          "a part dispatch carries every parameter a split holds");

            Internal::Graph::Node& node = *order.node;
            const std::optional<std::size_t> join_device = Internal::Graph::join_device_of(node);
            Wire::TaskDispatchMessage message;
            if (!join_device || order.parameters.size() > Wire::K_MAX_PART_DISPATCH_PARAMETERS ||
                !fill_operands(buffers_, node, *node.declared_split, order.part, message))
                return false;

            write_description(order.operation, node.name(), order.parameters, message);
            message.part_first = order.part.begin;
            message.part_last = order.part.end;
            message.task_id = sender_.allocate_task_id();
            message.device_index = static_cast<std::uint32_t>(device);

            const PeerID worker{order.executor.worker()->worker};
            const TaskSendStatus sent = sender_.send(
                message, OutgoingTask{node, worker, *join_device, std::nullopt,
                                      PartReturn{&end_, index}});
            if (sent == TaskSendStatus::Queued)
                sent_.fetch_add(1, std::memory_order_relaxed);
            return sent != TaskSendStatus::Refused;
        }

        Result<sycl::event> WorkerPartRunner::join(const PartExecutor&, span<const sycl::event>)
        {
            return make_error(Error{ErrorCode::InvalidArgument,
                                    "the runner of workers' parts was asked to join; a join runs "
                                    "on this machine."});
        }
    } // namespace Distributed
} // namespace SushiRuntime
