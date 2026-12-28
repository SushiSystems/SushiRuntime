/**************************************************************************/
/* lane_schedule.cpp                                                      */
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
 * @file lane_schedule.cpp
 * @brief Implements LaneSchedule, which lists a plan's nodes onto a lane count by upward rank.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#include "lane_schedule.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <numeric>
#include <utility>
#include <vector>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/execution/chain_dag.hpp>
#include <SushiRuntime/execution/node_cost_source.hpp>
#include <SushiRuntime/execution/replay_price.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            /**
             * @brief Returns each node's upward rank: its cost plus the longest path of costs and
             *        edge waits from it to the end of the step.
             */
            std::vector<double> upward_ranks(const ChainDag& dag,
                                             const std::vector<double>& node_ns, double edge_ns)
            {
                std::vector<double> rank(dag.size(), 0.0);
                for (std::size_t node = dag.size(); node-- > 0;)
                {
                    double after = 0.0;
                    for (const std::uint32_t successor : dag.successors(node))
                        after = std::max(after, edge_ns + rank[successor]);
                    rank[node] = node_ns[node] + after;
                }
                return rank;
            }

            /**
             * @brief Returns the positions by falling rank; a tie keeps the plan's order, so each
             *        node comes after its predecessors.
             */
            std::vector<std::uint32_t> by_falling_rank(const std::vector<double>& rank)
            {
                std::vector<std::uint32_t> order(rank.size());
                std::iota(order.begin(), order.end(), 0u);
                std::stable_sort(order.begin(), order.end(),
                                 [&rank](std::uint32_t a, std::uint32_t b)
                                 {
                                     return rank[a] > rank[b];
                                 });
                return order;
            }
        } // namespace

        std::vector<double> costs_by_position(const ChainDag& dag, const NodeCostSource& nodes)
        {
            std::vector<double> node_ns(dag.size());
            for (std::size_t node = 0; node < dag.size(); ++node)
                node_ns[node] = std::max(nodes.node_ns(node), 0.0);
            return node_ns;
        }

        LaneSchedule::LaneSchedule(const ChainDag& dag, const ReplayCosts& costs,
                                   const NodeCostSource& nodes)
            : dag_(dag),
              costs_(costs),
              node_ns_(costs_by_position(dag, nodes)),
              ranked_(by_falling_rank(upward_ranks(dag, node_ns_, costs.edge_ns)))
        {
        }

        LanePlan LaneSchedule::on(std::uint32_t lanes) const
        {
            SR_ASSERT(lanes > 0 && dag_.size() > 0,
                      "A schedule lists at least one node onto at least one lane.");
            std::vector<std::uint32_t> lane_of(dag_.size(), 0);
            std::vector<double> finish(dag_.size(), 0.0);
            std::vector<double> lane_ready(lanes, 0.0);
            std::uint32_t used = 0;
            for (const std::uint32_t node : ranked_)
            {
                std::uint32_t best_lane = 0;
                double best_finish = std::numeric_limits<double>::infinity();
                // Every lane past the first empty one is the same as that one.
                const std::uint32_t open = std::min(lanes, used + 1);
                for (std::uint32_t lane = 0; lane < open; ++lane)
                {
                    double ready = lane_ready[lane];
                    for (const std::uint32_t source : dag_.predecessors(node))
                        ready =
                            std::max(ready, finish[source] +
                                                (lane_of[source] != lane ? costs_.edge_ns : 0.0));
                    const double done = ready + node_ns_[node];
                    if (done < best_finish)
                    {
                        best_finish = done;
                        best_lane = lane;
                    }
                }
                lane_of[node] = best_lane;
                used = std::max(used, best_lane + 1);
                finish[node] = best_finish;
                lane_ready[best_lane] = best_finish;
            }
            return with_cheapest_ends(plan_on_lanes(dag_, used, std::move(lane_of), ranked_),
                                      node_ns_, costs_);
        }

    } // namespace Internal::Execution
} // namespace SushiRuntime
