/**************************************************************************/
/* node_return.hpp                                                        */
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
 * @file node_return.hpp
 * @brief Declares NodeReturn, through which every node the master took goes back to the scheduler.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;
        class OffloadSink;
    }

    namespace Distributed
    {
        class BufferExchange;
        class HeldNodes;
        class SharedBuffers;
        class WorkerDirectory;
        struct PendingTask;

        /**
         * @brief Gives nodes back to the scheduler, in the order each way back asks for.
         *
         * It is the one holder of the OffloadSink. A slot that frees up may be the one a held node
         * waits for, so a call that frees one offers the held nodes again. It owns no lock; any
         * thread may call it once bind() has returned.
         */
        class SUSHIRUNTIME_API NodeReturn final
        {
            public:
                /** @brief Builds a way back over bricks that outlive it; no sink is bound. */
                NodeReturn(SharedBuffers& buffers, BufferExchange& exchange,
                           WorkerDirectory& directory, HeldNodes& held) noexcept;

                NodeReturn(const NodeReturn&) = delete;
                NodeReturn& operator=(const NodeReturn&) = delete;
                NodeReturn(NodeReturn&&) = delete;
                NodeReturn& operator=(NodeReturn&&) = delete;

                /**
                 * @brief Stores the sink every node goes back through.
                 * @pre No other member was called; the sink outlives this object's calls.
                 */
                void bind(Internal::Graph::OffloadSink& sink) noexcept;

                /** @brief Returns whether a sink is bound. */
                [[nodiscard]] bool is_bound() const noexcept;

                /**
                 * @brief Returns tasks a removal of PendingTasks handed out, then offers the held
                 *        nodes again.
                 *
                 * A whole task ends its transfers, raises the version of its outputs and is queued
                 * for another dispatch. A part goes to its PartEnd, which runs it on this machine.
                 * @return The number of tasks handled; 0, with none touched, before bind().
                 */
                std::size_t resubmit(SushiRuntime::span<PendingTask> tasks) noexcept;

                /**
                 * @brief Offers nodes HeldNodes handed out to the scheduler again.
                 * @return The number of nodes handled; 0, with none touched, before bind().
                 */
                std::size_t offer(const std::vector<Internal::Graph::Node*>& nodes) noexcept;

                /** @brief Offers every held node again; none is offered before bind(). */
                void offer_held() noexcept;

                /** @brief Frees the slot of a task or part that did not leave. */
                void return_slot(PeerID worker) noexcept;

                /**
                 * @brief Completes a node a worker ran, whose outputs are in place.
                 * @pre A sink is bound, and the caller owns the node.
                 */
                void complete(Internal::Graph::Node& node);

                /**
                 * @brief Ends the node's run with @p error; the node does not run.
                 * @pre A sink is bound, and the caller owns the node.
                 */
                void fail(Internal::Graph::Node& node, const Error& error);

                /** @brief Returns how many tasks and parts resubmit() has taken. */
                [[nodiscard]] std::uint64_t resubmitted() const noexcept;

            private:
                /** @brief Ends the task's transfers and queues its node for another dispatch. */
                void rerun_whole(PendingTask& task) noexcept;

                /** @brief Ends the part's transfers and hands it to its PartEnd. */
                void rerun_part(PendingTask& task) noexcept;

                /**
                 * @brief Passes one node to the sink.
                 * @return False when the sink threw; the caller still holds the node's reference.
                 */
                [[nodiscard]] bool hand_over(Internal::Graph::Node& node,
                                             std::uint64_t task_id) noexcept;

                /// @brief Raises the version of an abandoned task's outputs.
                SharedBuffers& buffers_;

                /// @brief Ends the transfers of an abandoned task.
                BufferExchange& exchange_;

                /// @brief Counts the slots that are freed.
                WorkerDirectory& directory_;

                /// @brief Owns the nodes that wait for a worker.
                HeldNodes& held_;

                /// @brief Takes every node; null until bind().
                Internal::Graph::OffloadSink* sink_ = nullptr;

                /// @brief Tasks and parts resubmit() has taken.
                std::atomic<std::uint64_t> resubmitted_{0};
        };
    } // namespace Distributed
} // namespace SushiRuntime
