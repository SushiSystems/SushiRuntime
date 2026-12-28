/**************************************************************************/
/* lane_plan.hpp                                                          */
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
 * @file lane_plan.hpp
 * @brief Declares LanePlan, the lanes and the edges a replayed plan is recorded with.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        class ChainDag;

        /**
         * @brief Holds how a plan is recorded: the lane of each node, the order the nodes are added
         *        in, the edges kept, grouped by the node they enter, and the idle kernels at its
         *        two ends.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        struct SUSHIRUNTIME_API LanePlan
        {
            /** @brief The layout a planner made the plan for. */
            RecordedLayout layout = RecordedLayout::None;
            std::uint32_t lanes = 0;                 /**< Lanes the nodes run on; zero for no node. */
            std::vector<std::uint32_t> lane_of;      /**< The lane of each node, by position. */
            std::vector<std::uint32_t> record_order; /**< Positions in the order they are added; a kept edge's source comes first. */
            std::vector<std::size_t> edge_offsets;   /**< Node v's kept edges are at [edge_offsets[v], edge_offsets[v + 1]). */
            std::vector<std::uint32_t> edge_sources; /**< The source position of each kept edge. */
            bool opens_idle = false; /**< Whether one idle kernel runs before every root. */
            bool closes_idle = false; /**< Whether one idle kernel runs after every sink. */
            double predicted_ns = 0.0; /**< The step time the costs predict, or zero. */

            /** @brief Returns the positions of the nodes whose kept edges enter @p node. */
            [[nodiscard]] span<const std::uint32_t> sources_of(std::size_t node) const noexcept
            {
                return span<const std::uint32_t>(edge_sources.data() + edge_offsets[node],
                                                 edge_offsets[node + 1] - edge_offsets[node]);
            }

            /** @brief Returns the number of kept edges. */
            [[nodiscard]] std::size_t edge_count() const noexcept
            {
                return edge_sources.size();
            }

            /** @brief Returns the number of nodes no kept edge enters. */
            [[nodiscard]] std::size_t root_count() const noexcept;

            /**
             * @brief Returns the positions of the nodes no kept edge leaves, in ascending order.
             */
            [[nodiscard]] std::vector<std::uint32_t> sinks() const;
        };

        /**
         * @brief Returns the plan that runs each node after the one before it on its lane, and
         *        keeps an edge between lanes only when no kept edge already orders its nodes.
         * @param lane_of The lane of each node, below @p lanes.
         * @param record_order Every position once, each after its predecessors in @p dag.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        [[nodiscard]] SUSHIRUNTIME_API LanePlan plan_on_lanes(const ChainDag& dag, std::uint32_t lanes,
                                                              std::vector<std::uint32_t> lane_of,
                                                              std::vector<std::uint32_t> record_order);

    } // namespace Execution
} // namespace SushiRuntime
