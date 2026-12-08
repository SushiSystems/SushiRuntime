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
#include <chrono>
#include <memory>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/task/join_device.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/buffer_exchange/part_output_landing.hpp>
#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Holds a part's dispatch and what its bytes are, before it is sent. */
            struct PartDispatch
            {
                Wire::TaskDispatchMessage message; /**< The frame's fields. */
                std::vector<ByteRuns> runs;        /**< The runs of each output, in outputs order. */
            };

            /** @brief Returns the index of @p part among the node's placed parts, or nothing. */
            [[nodiscard]] std::optional<std::size_t> part_index_of(const Internal::Graph::Node& node,
                                                                   const SplitPart& part) noexcept
            {
                if (node.placed_split == nullptr)
                    return std::nullopt;
                const std::vector<Internal::Graph::SplitDispatchPart>& parts = node.placed_split->parts;
                for (std::size_t index = 0; index < parts.size(); ++index)
                {
                    if (parts[index].part.begin == part.begin && parts[index].part.end == part.end)
                        return index;
                }
                return std::nullopt;
            }

            /** @brief Returns whether @p position is the position of an operand @p split writes. */
            [[nodiscard]] const OperandMap* written_at(const NodeSplit& split, std::size_t position) noexcept
            {
                const auto found = std::find_if(split.writes.begin(), split.writes.end(),
                                                [position](const OperandMap& map) { return map.operand == position; });
                return found == split.writes.end() ? nullptr : &*found;
            }

            /**
             * @brief Fills the operands of @p order's dispatch: each operand the split writes is an output with the
             *        runs the part writes, every other one an input, in operand order.
             * @return False when a node has no pointers or an operand is not a shared buffer.
             */
            [[nodiscard]] bool fill_operands(const SharedBuffers& buffers, Internal::Graph::Node& node,
                                             const NodeSplit& split, const SplitPart& part, PartDispatch& out)
            {
                const Internal::Graph::KernelPointers* pointers = node.kernel_pointers();
                if (pointers == nullptr)
                    return false;
                for (std::size_t position = 0; position < pointers->size(); ++position)
                {
                    const std::optional<BufferHandle> handle = buffers.lookup(pointers->handle_of(position));
                    if (!handle)
                        return false;
                    const OperandMap* written = written_at(split, position);
                    if (written == nullptr)
                    {
                        out.message.inputs.push_back(*handle);
                        continue;
                    }
                    const ByteRuns runs = written->map.region_of(part);
                    out.message.outputs.push_back(*handle);
                    out.message.part_outputs.push_back(Wire::PartOutput{static_cast<std::uint32_t>(position), runs});
                    out.runs.push_back(runs);
                }
                return true;
            }

            /** @brief Copies the order's operation, parameters, range and the node's name into @p message. */
            [[nodiscard]] bool fill_description(const Internal::Graph::PartOrder& order,
                                                const Internal::Graph::Node& node, Wire::TaskDispatchMessage& message)
            {
                static_assert(Wire::K_MAX_PART_DISPATCH_PARAMETERS == K_MAX_SPLIT_PARAMETERS,
                              "a part dispatch carries every parameter a split holds");

                if (order.parameters.size() > Wire::K_MAX_PART_DISPATCH_PARAMETERS)
                    return false;
                message.operation = order.operation;
                const std::string_view name = node.name() != nullptr ? node.name() : "";
                message.name.assign(name.substr(0, Wire::K_MAX_DISPATCH_NAME_BYTES));
                message.parameters.assign(order.parameters.begin(), order.parameters.end());
                message.part_first = order.part.begin;
                message.part_last = order.part.end;
                return true;
            }
        } // namespace

        WorkerPartRunner::WorkerPartRunner(SharedBuffers& buffers, BufferExchange& exchange,
                                           WorkerDirectory& directory, PendingTasks& pending,
                                           Transport& transport) noexcept
            : buffers_(buffers), exchange_(exchange), directory_(directory), pending_(pending), transport_(transport)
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
                                    "the runner of workers' parts was handed a part on a queue of this machine."});
        }

        Result<Internal::Graph::PartStart> WorkerPartRunner::run(const Internal::Graph::PartOrder& order)
        {
            Internal::Graph::PartSink* const sink = this->sink();
            const WorkerDevice* remote = order.executor.worker();
            Internal::Graph::Node* const node = order.node;
            if (sink == nullptr || remote == nullptr || node == nullptr || node->declared_split == nullptr)
                return make_error(Error{ErrorCode::InvalidArgument,
                                        "a part was handed to the runner of workers' parts with no node, no split, no "
                                        "worker device or before a sink was bound; run it through a scheduler."});
            const std::optional<std::size_t> index = part_index_of(*node, order.part);
            if (!index)
                return make_error(Error{ErrorCode::InvalidArgument,
                                        std::string("node ") + node->name() + " was handed a part it was not cut into."});

            // The share and the reference exist before anything can end the part.
            node->add_ref();
            node->split_progress.add_remote();

            const PeerID worker{remote->worker};
            const std::optional<std::size_t> device = directory_.device_index(worker, remote->device);
            const std::optional<std::size_t> landing = Internal::Graph::join_device_of(*node);
            PartDispatch dispatch;
            const bool sendable = device && landing && directory_.runs_parts(worker) &&
                                  fill_description(order, *node, dispatch.message) &&
                                  fill_operands(buffers_, *node, *node->declared_split, order.part, dispatch);
            if (!sendable)
            {
                SR_LOG_DEBUG(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "part {} of node {} cannot go to worker {}; it runs on this machine",
                             *index, node->name(), worker.value);
                sink->rerun_part(*node, *index);
                return Internal::Graph::PartStart::counted();
            }

            const std::uint64_t task_id = pending_.allocate_task_id();
            dispatch.message.task_id = task_id;
            dispatch.message.device_index = static_cast<std::uint32_t>(*device);
            std::vector<std::byte> payload;
            const bool encoded = dispatch.message.encode(payload) == Wire::CodecStatus::Ok;
            const span<const BufferHandle> inputs(dispatch.message.inputs.data(), dispatch.message.inputs.size());
            const span<const BufferHandle> outputs(dispatch.message.outputs.data(), dispatch.message.outputs.size());
            if (encoded)
                exchange_.declare_landing(task_id, std::make_unique<PartOutputLanding>(
                                                       task_id, *landing, inputs, outputs,
                                                       span<const ByteRuns>(dispatch.runs.data(), dispatch.runs.size())));
            const bool inserted = encoded && pending_.insert(task_id, *node, worker, outputs,
                                                             std::chrono::steady_clock::now(), std::nullopt,
                                                             PartReturn{&end_, *index});
            if (!inserted)
            {
                exchange_.forget_task(task_id);
                sink->rerun_part(*node, *index);
                return Internal::Graph::PartStart::counted();
            }

            // The pending table owns the node from here; a removal on another thread may hand it on.
            const SendStatus status = transport_.send(worker, MessageType::TaskDispatch,
                                                      span<const std::byte>(payload.data(), payload.size()));
            if (status == SendStatus::Queued)
            {
                sent_.fetch_add(1, std::memory_order_relaxed);
                return Internal::Graph::PartStart::counted();
            }
            // A removal that got there first owns the part and hands it back itself.
            const std::optional<PendingTask> undone = pending_.take(task_id, worker);
            if (undone.has_value())
            {
                exchange_.forget_task(task_id);
                sink->rerun_part(*undone->node, *index);
            }
            return Internal::Graph::PartStart::counted();
        }

        Result<sycl::event> WorkerPartRunner::join(const PartExecutor&, span<const sycl::event>)
        {
            return make_error(Error{ErrorCode::InvalidArgument,
                                    "the runner of workers' parts was asked to join; a join runs on this machine."});
        }
    } // namespace Distributed
} // namespace SushiRuntime
