/**************************************************************************/
/* queue_recorded_chain.hpp                                               */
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
 * @file queue_recorded_chain.hpp
 * @brief Declares QueueRecordedChain, a plan recorded on one lane through an in-order queue.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#pragma once

#include "sycl_graph.hpp"

#if SR_HAS_SYCL_GRAPH

#include <cstddef>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/graph/recorded_steps.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>

#include "recorded_captures.hpp"
#include "replay_executable.hpp"

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;
    }

    namespace Internal::Device
    {
        class DeviceQueueSet;
    }

    namespace Internal::Execution
    {
        /**
         * @brief Holds steps of a chained plan recorded on a private in-order queue, each node
         *        after the one before it; the recording an explicit one falls back to.
         * @see modules/engine/execution/source/chain_replay.md
         */
        class QueueRecordedChain final : public Internal::Graph::RecordedSteps
        {
            public:
                /**
                 * @brief Records every node of @p order @p copies times on a private in-order queue
                 *        of @p queue's device, then finalizes the graph.
                 * @param devices The set @p queue is one of.
                 * @param order Nodes replay_refusal() accepted, in the chain's order.
                 * @pre @p copies is at least one; one when a node of @p order is LateWindow.
                 * @throws What allocating, recording or finalizing throws.
                 */
                QueueRecordedChain(Device::DeviceQueueSet& devices, const sycl::queue& queue,
                                   const std::vector<Internal::Graph::Node*>& order,
                                   std::size_t copies, Profile::Collector& collector);

                /** @brief Returns how many copies of the step the graph holds. */
                [[nodiscard]] std::size_t steps() const noexcept override
                {
                    return copies_;
                }

                /** @brief Submits the recorded steps, after the replay in flight when they read words. */
                void submit(sycl::queue& queue, std::size_t /*before_drain*/) override
                {
                    executable_.submit(queue);
                }

                /** @brief Returns whether every node dispatches what it did when recorded. */
                [[nodiscard]] bool is_current() override
                {
                    return captures_.are_current();
                }

                /** @brief Returns one lane of the plan's nodes, each after the one before it. */
                [[nodiscard]] ReplayStatistics statistics() const override;

            private:
                /** @brief The private in-order queue the nodes are recorded through. */
                sycl::queue recording_;
                std::size_t copies_;          /**< Steps the graph holds. */
                RecordedCaptures captures_;   /**< What each node dispatched when recorded. */
                ReplayExecutable executable_; /**< The finalized graph and its words. */
        };

    } // namespace Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
