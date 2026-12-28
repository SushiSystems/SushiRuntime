/**************************************************************************/
/* explicit_recorded_graph.hpp                                            */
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
 * @file explicit_recorded_graph.hpp
 * @brief Declares ExplicitRecordedGraph, a plan recorded node by node with its lane plan's edges.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include "sycl_graph.hpp"

#if SR_HAS_SYCL_GRAPH

#include <cstddef>
#include <cstdint>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/graph/recorded_steps.hpp>
#include <SushiRuntime/graph/refreshable_steps.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>
#include <SushiRuntime/execution/lane_plan.hpp>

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
         * @brief Holds steps of a chained plan recorded node by node, each after the nodes its lane
         *        plan keeps edges from, so independent lanes run at once, with the plan's idle
         *        kernels before the first step's roots and after the last step's sinks.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class ExplicitRecordedGraph final : public Internal::Graph::RecordedSteps,
                                            public Internal::Graph::RefreshableSteps
        {
            public:
                /**
                 * @brief Records @p copies copies of @p order's nodes with @p lanes's edges, each copy
                 *        after the one before it, and finalizes the graph, updatable if @p updatable.
                 * @param devices The set @p queue is one of; outlives this object, as @p collector.
                 * @pre @p copies is at least one; one when a node of @p order is LateWindow.
                 * @throws What a node's command group, the recording or the finalize throws.
                 */
                ExplicitRecordedGraph(Device::DeviceQueueSet& devices, const sycl::queue& queue,
                                      const std::vector<Internal::Graph::Node*>& order,
                                      LanePlan lanes, std::size_t copies, bool updatable,
                                      Profile::Collector& collector);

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

                /** @brief Returns this recording when it was finalized updatable, otherwise null. */
                [[nodiscard]] Internal::Graph::RefreshableSteps* refreshable() noexcept override
                {
                    return updatable_ ? this : nullptr;
                }

                /**
                 * @brief Records the nodes' current work with the same lanes and edges and updates
                 *        the executable graph with it.
                 * @return Whether the graph holds the nodes' work; false, with nothing changed, when a
                 *         node's kernel is not the one recorded, which an update cannot replace.
                 * @throws What recording or updating throws.
                 */
                [[nodiscard]] bool refresh() override;

                /**
                 * @brief Returns the layout, size and predicted step time the graph was recorded
                 *        with.
                 */
                [[nodiscard]] ReplayStatistics statistics() const override;

            private:
                /**
                 * @brief Records every copy of the plan's nodes into a new graph and returns it.
                 */
                [[nodiscard]] ModifiableGraph record();

                Device::DeviceQueueSet& devices_; /**< The set the plan's queue is one of. */
                std::size_t device_;              /**< The device of the plan's queue. */

                /** @brief The private out-of-order queue the nodes are recorded through. */
                sycl::queue recording_;
                LanePlan lanes_; /**< The lanes, edges and idle kernels recorded. */
                std::vector<std::uint32_t> ends_; /**< Positions no kept edge leaves, which end a copy. */
                std::size_t copies_;              /**< Steps the graph holds. */
                bool updatable_;                  /**< Whether the graph was finalized updatable. */
                Profile::Collector& collector_;   /**< Records the zones of recording and refresh. */
                RecordedCaptures captures_;       /**< What each node dispatched when last recorded. */
                ReplayExecutable executable_;     /**< The finalized graph and its words. */
        };

    } // namespace Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
