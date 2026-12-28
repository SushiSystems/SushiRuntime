/**************************************************************************/
/* lane_schedule.hpp                                                      */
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
 * @file lane_schedule.hpp
 * @brief Declares LaneSchedule, which lists a plan's nodes onto a lane count by upward rank.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include <cstdint>
#include <vector>

#include <SushiRuntime/execution/lane_plan.hpp>
#include <SushiRuntime/execution/replay_costs.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        class ChainDag;
        class NodeCostSource;

        /**
         * @brief Returns the cost @p nodes gives each node of @p dag, by position, at least zero.
         */
        [[nodiscard]] std::vector<double> costs_by_position(const ChainDag& dag,
                                                            const NodeCostSource& nodes);

        /**
         * @brief Lists the nodes of one plan, highest upward rank first, onto the lanes on which
         *        each finishes first, and returns the recording of any lane count asked for.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class LaneSchedule final
        {
            public:
                /**
                 * @brief Reads each node's cost from @p nodes and ranks the nodes of @p dag.
                 * @param dag,costs Outlive this object.
                 */
                LaneSchedule(const ChainDag& dag, const ReplayCosts& costs,
                             const NodeCostSource& nodes);

                /**
                 * @brief Returns the plan on at most @p lanes lanes, with the idle kernels that
                 *        make it cheapest and its price.
                 * @pre @p lanes is at least one and the plan has a node.
                 */
                [[nodiscard]] LanePlan on(std::uint32_t lanes) const;

            private:
                const ChainDag& dag_;               /**< The plan's dependencies. */
                const ReplayCosts& costs_;          /**< The device's replay costs. */
                std::vector<double> node_ns_;       /**< The cost of each node, by position. */
                std::vector<std::uint32_t> ranked_; /**< Positions by falling upward rank. */
        };

    } // namespace Internal::Execution
} // namespace SushiRuntime
