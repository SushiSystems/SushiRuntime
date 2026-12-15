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
#include <limits>
#include <numeric>
#include <utility>
#include <vector>

#include <SushiRuntime/execution/chain_dag.hpp>
#include <SushiRuntime/execution/node_cost_source.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            /** @brief Holds one schedule of the plan onto a lane count and its predicted step. */
            struct Schedule
            {
                std::uint32_t lanes = 0;            /**< Lanes the schedule uses. */
                std::vector<std::uint32_t> lane_of; /**< The lane of each node, by position. */
                double predicted_ns = 0.0;          /**< The step the costs predict for it. */
            };

            /**
             * @brief Returns each node's upward rank: its cost plus the longest path of costs and
             *        edge waits from it to the end of the step.
             */
            std::vector<double> upward_ranks(const ChainDag& dag, const std::vector<double>& cost,
                                             double edge_ns)
            {
                std::vector<double> rank(dag.size(), 0.0);
                for (std::size_t node = dag.size(); node-- > 0;)
                {
                    double after = 0.0;
                    for (const std::uint32_t successor : dag.successors(node))
                        after = std::max(after, edge_ns + rank[successor]);
                    rank[node] = cost[node] + after;
                }
                return rank;
            }

            /**
             * @brief Returns the positions by falling rank; a tie keeps the plan's order, so each
             *        node comes after its predecessors.
             */
            std::vector<std::uint32_t> priority_order(const std::vector<double>& rank)
            {
                std::vector<std::uint32_t> order(rank.size());
                std::iota(order.begin(), order.end(), 0u);
                std::stable_sort(order.begin(), order.end(), [&rank](std::uint32_t a, std::uint32_t b)
                {
                    return rank[a] > rank[b];
                });
                return order;
            }

            /**
             * @brief Lists @p priority onto at most @p lanes lanes, each node on the lane where it
             *        finishes first, and predicts the step.
             */
            Schedule schedule_on(const ChainDag& dag, const std::vector<double>& cost,
                                 const std::vector<std::uint32_t>& priority, std::uint32_t lanes,
                                 const ReplayCosts& costs)
            {
                Schedule schedule;
                schedule.lane_of.assign(dag.size(), 0);
                std::vector<double> finish(dag.size(), 0.0);
                std::vector<double> lane_ready(lanes, 0.0);
                double makespan = 0.0;
                for (const std::uint32_t node : priority)
                {
                    std::uint32_t best_lane = 0;
                    double best_finish = std::numeric_limits<double>::infinity();
                    // Every lane past the first empty one is the same as that one.
                    const std::uint32_t open = std::min(lanes, schedule.lanes + 1);
                    for (std::uint32_t lane = 0; lane < open; ++lane)
                    {
                        double ready = lane_ready[lane];
                        std::size_t crossing = 0;
                        for (const std::uint32_t source : dag.predecessors(node))
                        {
                            const bool across = schedule.lane_of[source] != lane;
                            crossing += across ? 1 : 0;
                            ready = std::max(ready, finish[source] + (across ? costs.edge_ns : 0.0));
                        }
                        if (crossing > 1)
                            ready += costs.join_ns * static_cast<double>(crossing - 1);
                        const double done = ready + cost[node];
                        if (done < best_finish)
                        {
                            best_finish = done;
                            best_lane = lane;
                        }
                    }
                    schedule.lane_of[node] = best_lane;
                    schedule.lanes = std::max(schedule.lanes, best_lane + 1);
                    finish[node] = best_finish;
                    lane_ready[best_lane] = best_finish;
                    makespan = std::max(makespan, best_finish);
                }
                schedule.predicted_ns =
                    std::max(costs.launch_ns, makespan + costs.lane_ns * static_cast<double>(schedule.lanes));
                return schedule;
            }
        } // namespace

        CostedLanePlanner::CostedLanePlanner(const ReplayCosts& costs, const NodeCostSource& nodes) noexcept
            : costs_(costs), nodes_(nodes)
        {

        }

        LanePlan CostedLanePlanner::plan(const ChainDag& dag) const
        {
            if (dag.size() == 0)
                return plan_on_lanes(dag, 0, {}, {});

            std::vector<double> cost(dag.size());
            for (std::size_t node = 0; node < dag.size(); ++node)
                cost[node] = std::max(nodes_.node_ns(node), 0.0);
            const std::vector<std::uint32_t> priority = priority_order(upward_ranks(dag, cost, costs_.edge_ns));

            const std::uint32_t widest = static_cast<std::uint32_t>(std::max<std::size_t>(dag.width(), 1));
            Schedule best;
            bool chosen = false;
            for (std::uint32_t lanes = 1;; lanes = std::min(lanes * 2, widest))
            {
                Schedule candidate = schedule_on(dag, cost, priority, lanes, costs_);
                // Only a strictly shorter step takes more lanes.
                if (!chosen || candidate.predicted_ns < best.predicted_ns)
                {
                    best = std::move(candidate);
                    chosen = true;
                }
                if (lanes == widest)
                    break;
            }

            LanePlan plan = plan_on_lanes(dag, best.lanes, std::move(best.lane_of), priority);
            plan.predicted_ns = best.predicted_ns;
            return plan;
        }

    } // namespace Execution
} // namespace SushiRuntime
