/**************************************************************************/
/* fixed_lane_planner.cpp                                                 */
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
 * @file fixed_lane_planner.cpp
 * @brief Implements FixedLanePlanner, which records a plan on a lane count it is given.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#include <SushiRuntime/execution/fixed_lane_planner.hpp>

#include <cstdint>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/execution/chain_dag.hpp>
#include <SushiRuntime/execution/node_cost_source.hpp>

#include "lane_schedule.hpp"

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        FixedLanePlanner::FixedLanePlanner(std::uint32_t lanes, const ReplayCosts& costs,
                                           const NodeCostSource& nodes) noexcept
            : lanes_(lanes), costs_(costs), nodes_(nodes)
        {
            SR_ASSERT(lanes_ > 0, "A plan is recorded on at least one lane.");
        }

        LanePlan FixedLanePlanner::plan(const ChainDag& dag) const
        {
            if (dag.size() == 0)
                return plan_on_lanes(dag, 0, {}, {});
            LanePlan plan = LaneSchedule(dag, costs_, nodes_).on(lanes_);
            plan.layout = RecordedLayout::FixedLanes;
            return plan;
        }

    } // namespace Internal::Execution
} // namespace SushiRuntime
