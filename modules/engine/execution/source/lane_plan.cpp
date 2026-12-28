/**************************************************************************/
/* lane_plan.cpp                                                          */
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
 * @file lane_plan.cpp
 * @brief Implements LanePlan's roots and sinks and plan_on_lanes(), which keeps the edges needed.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#include <SushiRuntime/execution/lane_plan.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/execution/chain_dag.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            /** @brief Marks a lane with no node added yet. */
            constexpr std::uint32_t K_NO_NODE = static_cast<std::uint32_t>(-1);
        } // namespace

        std::size_t LanePlan::root_count() const noexcept
        {
            std::size_t roots = 0;
            for (std::size_t node = 0; node < lane_of.size(); ++node)
                roots += sources_of(node).empty() ? 1 : 0;
            return roots;
        }

        std::vector<std::uint32_t> LanePlan::sinks() const
        {
            std::vector<bool> left(lane_of.size(), false);
            for (const std::uint32_t source : edge_sources)
                left[source] = true;
            std::vector<std::uint32_t> ends;
            for (std::size_t node = 0; node < left.size(); ++node)
                if (!left[node])
                    ends.push_back(static_cast<std::uint32_t>(node));
            return ends;
        }

        LanePlan plan_on_lanes(const ChainDag& dag, std::uint32_t lanes, std::vector<std::uint32_t> lane_of,
                               std::vector<std::uint32_t> record_order)
        {
            const std::size_t nodes = dag.size();
            SR_ASSERT(lane_of.size() == nodes && record_order.size() == nodes,
                      "A lane plan names one lane and one recording slot per node.");

            LanePlan plan;
            plan.lanes = lanes;
            plan.lane_of = std::move(lane_of);
            plan.record_order = std::move(record_order);

            // A node's clock holds, per lane, one past the last position on it ordered before the node.
            std::vector<std::uint32_t> clocks(nodes * lanes, 0);
            std::vector<std::uint32_t> slot_on_lane(nodes, 0);
            std::vector<std::uint32_t> rank_of(nodes, 0);
            std::vector<std::uint32_t> lane_last(lanes, K_NO_NODE);
            std::vector<std::uint32_t> lane_length(lanes, 0);
            for (std::size_t rank = 0; rank < nodes; ++rank)
                rank_of[plan.record_order[rank]] = static_cast<std::uint32_t>(rank);

            std::vector<std::vector<std::uint32_t>> kept(nodes);
            std::vector<std::uint32_t> before;
            for (const std::uint32_t node : plan.record_order)
            {
                const std::uint32_t lane = plan.lane_of[node];
                std::uint32_t* clock = clocks.data() + static_cast<std::size_t>(node) * lanes;
                slot_on_lane[node] = lane_length[lane]++;
                if (lane_last[lane] != K_NO_NODE)
                {
                    const std::uint32_t previous = lane_last[lane];
                    const std::uint32_t* earlier = clocks.data() + static_cast<std::size_t>(previous) * lanes;
                    std::copy(earlier, earlier + lanes, clock);
                    clock[lane] = slot_on_lane[previous] + 1;
                    kept[node].push_back(previous);
                }
                lane_last[lane] = node;

                // The latest predecessor first, so its clock covers most of the earlier ones.
                const span<const std::uint32_t> predecessors = dag.predecessors(node);
                before.assign(predecessors.begin(), predecessors.end());
                std::sort(before.begin(), before.end(), [&rank_of](std::uint32_t a, std::uint32_t b)
                {
                    return rank_of[a] > rank_of[b];
                });
                for (const std::uint32_t source : before)
                {
                    SR_ASSERT(rank_of[source] < rank_of[node],
                              "A lane plan records each node after its predecessors.");
                    const std::uint32_t source_lane = plan.lane_of[source];
                    if (clock[source_lane] > slot_on_lane[source])
                        continue;
                    kept[node].push_back(source);
                    const std::uint32_t* known = clocks.data() + static_cast<std::size_t>(source) * lanes;
                    for (std::uint32_t other = 0; other < lanes; ++other)
                        clock[other] = std::max(clock[other], known[other]);
                    clock[source_lane] = std::max(clock[source_lane], slot_on_lane[source] + 1);
                }
            }

            plan.edge_offsets.assign(nodes + 1, 0);
            for (std::size_t node = 0; node < nodes; ++node)
                plan.edge_offsets[node + 1] = plan.edge_offsets[node] + kept[node].size();
            plan.edge_sources.reserve(plan.edge_offsets[nodes]);
            for (std::size_t node = 0; node < nodes; ++node)
            {
                std::sort(kept[node].begin(), kept[node].end());
                plan.edge_sources.insert(plan.edge_sources.end(), kept[node].begin(), kept[node].end());
            }
            return plan;
        }

    } // namespace Execution
} // namespace SushiRuntime
