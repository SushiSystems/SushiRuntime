/**************************************************************************/
/* every_edge_planner.cpp                                                 */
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
 * @file every_edge_planner.cpp
 * @brief Implements EveryEdgePlanner, which records every dependency of a plan as an edge.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/README.md
 */

#include <SushiRuntime/execution/every_edge_planner.hpp>

#include <cstddef>
#include <cstdint>
#include <numeric>

#include <SushiRuntime/execution/chain_dag.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        LanePlan EveryEdgePlanner::plan(const ChainDag& dag) const
        {
            const std::size_t nodes = dag.size();
            LanePlan plan;
            plan.layout = RecordedLayout::EveryEdge;
            plan.lanes = static_cast<std::uint32_t>(nodes);
            plan.lane_of.resize(nodes);
            std::iota(plan.lane_of.begin(), plan.lane_of.end(), 0u);
            plan.record_order = plan.lane_of;
            plan.edge_offsets.resize(nodes + 1, 0);
            plan.edge_sources.reserve(dag.edge_count());
            for (std::size_t node = 0; node < nodes; ++node)
            {
                const span<const std::uint32_t> sources = dag.predecessors(node);
                plan.edge_sources.insert(plan.edge_sources.end(), sources.begin(), sources.end());
                plan.edge_offsets[node + 1] = plan.edge_sources.size();
            }
            return plan;
        }

    } // namespace Execution
} // namespace SushiRuntime
