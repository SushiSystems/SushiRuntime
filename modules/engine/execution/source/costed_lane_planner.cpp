/**************************************************************************/
/* costed_lane_planner.cpp                                                */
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
 * @file costed_lane_planner.cpp
 * @brief Implements CostedLanePlanner, which records a plan on the lane count it predicts fastest.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#include <SushiRuntime/execution/costed_lane_planner.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>

#include <SushiRuntime/execution/chain_dag.hpp>
#include <SushiRuntime/execution/node_cost_source.hpp>

#include "lane_schedule.hpp"

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        CostedLanePlanner::CostedLanePlanner(const ReplayCosts& costs, const NodeCostSource& nodes) noexcept
            : costs_(costs), nodes_(nodes)
        {

        }

        LanePlan CostedLanePlanner::plan(const ChainDag& dag) const
        {
            if (dag.size() == 0)
                return plan_on_lanes(dag, 0, {}, {});

            const LaneSchedule schedule(dag, costs_, nodes_);
            const std::size_t useful =
                std::min(std::max<std::size_t>(dag.width(), 1), std::size_t{K_MOST_LANES});
            const std::uint32_t most = static_cast<std::uint32_t>(useful);
            LanePlan best = schedule.on(1);
            for (std::uint32_t lanes = 1; lanes < most;)
            {
                lanes = std::min(lanes * 2, most);
                LanePlan candidate = schedule.on(lanes);
                // Only a strictly shorter step takes more lanes.
                if (candidate.predicted_ns < best.predicted_ns)
                    best = std::move(candidate);
            }
            best.layout = RecordedLayout::CostedLanes;
            return best;
        }

    } // namespace Execution
} // namespace SushiRuntime
