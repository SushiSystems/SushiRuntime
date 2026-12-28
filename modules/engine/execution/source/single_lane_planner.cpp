/**************************************************************************/
/* single_lane_planner.cpp                                                */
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
 * @file single_lane_planner.cpp
 * @brief Implements SingleLanePlanner, which records a plan's nodes as one lane.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#include <SushiRuntime/execution/single_lane_planner.hpp>

#include <cstdint>
#include <numeric>
#include <utility>
#include <vector>

#include <SushiRuntime/execution/chain_dag.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        LanePlan SingleLanePlanner::plan(const ChainDag& dag) const
        {
            std::vector<std::uint32_t> order(dag.size());
            std::iota(order.begin(), order.end(), 0u);
            LanePlan plan =
                plan_on_lanes(dag, dag.size() == 0 ? 0u : 1u,
                              std::vector<std::uint32_t>(dag.size(), 0u), std::move(order));
            plan.layout = RecordedLayout::OneLane;
            return plan;
        }

    } // namespace Execution
} // namespace SushiRuntime
