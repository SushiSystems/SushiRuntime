/**************************************************************************/
/* task_resubmission.hpp                                                  */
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
 * @file task_resubmission.hpp
 * @brief Declares the functions that return nodes to the scheduler, producers of lost data first.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <cstddef>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>
#include <SushiRuntime/offload_coordination/held_nodes.hpp>
#include <SushiRuntime/offload_coordination/producer_table.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;
        class OffloadSink;
    }

    namespace Distributed
    {
        /**
         * @brief Returns tasks a removal of PendingTasks handed out to the scheduler.
         * Per task, in order: bump its outputs in the shared buffers, forget its transfer progress,
         * lower its worker's inflight count, pass the node to OffloadSink::resubmit(). An
         * exception out of the sink is caught without a rethrow, logged, and the node released.
         * A task that runs a part bumps nothing and goes to its PartReturn's PartEnd, to run on this machine.
         * @return The number of tasks handled, for the redispatched counter.
         */
        SUSHIRUNTIME_API std::size_t resubmit_tasks(SushiRuntime::span<PendingTask> tasks,
                                                    SharedBuffers& buffers,
                                                    BufferExchange& exchange,
                                                    WorkerDirectory& directory,
                                                    Internal::Graph::OffloadSink& sink) noexcept;

        /**
         * @brief Moves the producers of lost instances to the front of @p tasks.
         *
         * The producers keep the handle order of @p lost, each once; the other tasks keep
         * their order after them. A producer missing from @p tasks was taken by another
         * removal, which returns it to the scheduler itself.
         * @return The number of lost instances whose producer is not in @p tasks.
         */
        SUSHIRUNTIME_API std::size_t order_for_rebuild(SushiRuntime::span<const LostInstance> lost,
                                                       std::vector<PendingTask>& tasks);

        /**
         * @brief Offers nodes HeldNodes handed out to the scheduler again.
         *
         * Each node goes to OffloadSink::resubmit(); an exception out of the sink is caught
         * without a rethrow, logged, and the node released after @p held forgets its first offer.
         * @return The number of nodes handled.
         */
        SUSHIRUNTIME_API std::size_t reoffer_nodes(const std::vector<Internal::Graph::Node*>& nodes,
                                                   HeldNodes& held,
                                                   Internal::Graph::OffloadSink& sink) noexcept;

    } // namespace Distributed
} // namespace SushiRuntime
