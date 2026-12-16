/**************************************************************************/
/* lane_candidates.cpp                                                    */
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
 * @file lane_candidates.cpp
 * @brief Implements lane_candidates(), the lane plans a chained plan may be recorded with.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
 */

#include "lane_candidates.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/machine/replay_lanes.hpp>
#include <SushiRuntime/observability/profiling_ledger.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/report/node_event_record.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/execution/chain_dag.hpp>
#include <SushiRuntime/execution/costed_lane_planner.hpp>
#include <SushiRuntime/execution/every_edge_planner.hpp>
#include <SushiRuntime/execution/execution_log_category.hpp>
#include <SushiRuntime/execution/ledger_node_costs.hpp>
#include <SushiRuntime/execution/replay_cost_source.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/execution/single_lane_planner.hpp>
#include <SushiRuntime/execution/wave_node_costs.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            using Internal::Graph::Node;

            /** @brief Names the cost model's plan in the race's log line. */
            constexpr const char* K_COSTED = "costed";

            /** @brief Names the plan with every dependency as an edge. */
            constexpr const char* K_EVERY_EDGE = "every-edge";

            /** @brief Names the plan on one lane. */
            constexpr const char* K_ONE_LANE = "one-lane";

            /** @brief Returns the work-items @p device holds at once: its compute units times a work-group. */
            std::uint64_t resident_items(const sycl::device& device)
            {
                const std::uint64_t units = device.get_info<sycl::info::device::max_compute_units>();
                const std::uint64_t group = device.get_info<sycl::info::device::max_work_group_size>();
                return units * group;
            }

            /** @brief Returns each node's launched width, by its position in @p order. */
            std::vector<std::size_t> widths_of(const std::vector<Node*>& order)
            {
                std::vector<std::size_t> widths;
                widths.reserve(order.size());
                for (const Node* node : order)
                    widths.push_back(node->baked_width);
                return widths;
            }

            /** @brief Returns each node's registration index, by its position in @p order. */
            std::vector<std::uint32_t> registrations_of(const std::vector<Node*>& order)
            {
                std::vector<std::uint32_t> registrations;
                registrations.reserve(order.size());
                for (const Node* node : order)
                    registrations.push_back(node->registration_index);
                return registrations;
            }

            /**
             * @brief Returns the lanes a costed planner chooses for @p dag from the costs of
             *        @p queue's device, or one lane when they are not known.
             */
            LanePlan costed_lanes(RuntimeContext& context, const Internal::Graph::CompiledGraph& graph,
                                  sycl::queue& queue, const ChainDag& dag)
            {
                const std::optional<ReplayCosts> costs = context.replay_costs().costs_on(queue);
                if (!costs)
                    return SingleLanePlanner().plan(dag);
                const std::vector<Node*>& order = graph.chain.order;
                const WaveNodeCosts waves(widths_of(order), costs->node_ns, resident_items(queue.get_device()));
                std::vector<NodeEventRecord> records;
                graph.profiling_ledger.read(records);
                const LedgerNodeCosts measured(records, registrations_of(order), waves);
                return CostedLanePlanner(*costs, measured).plan(dag);
            }

            /** @brief Returns whether @p a and @p b add the same nodes in the same order with the same edges. */
            bool records_alike(const LanePlan& a, const LanePlan& b) noexcept
            {
                return a.record_order == b.record_order && a.edge_offsets == b.edge_offsets &&
                       a.edge_sources == b.edge_sources;
            }

            /** @brief Appends @p plan to @p candidates under @p name unless a candidate records alike. */
            void add_distinct(std::vector<LaneCandidate>& candidates, const char* name, LanePlan plan)
            {
                for (const LaneCandidate& kept : candidates)
                    if (records_alike(kept.plan, plan))
                        return;
                candidates.push_back(LaneCandidate{name, std::move(plan)});
            }
        } // namespace

        std::vector<LaneCandidate> lane_candidates(RuntimeContext& context, const Internal::Graph::CompiledGraph& graph,
                                                   sycl::queue& queue)
        {
            SR_ZONE(context.profile_collector(), "chain.lanes");
            const ChainDag dag = ChainDag::of(graph.chain.order);
            std::vector<LaneCandidate> candidates;
            switch (context.settings().replay_lanes)
            {
                case ReplayLanes::EveryEdge:
                    add_distinct(candidates, K_EVERY_EDGE, EveryEdgePlanner().plan(dag));
                    break;
                case ReplayLanes::Single:
                    add_distinct(candidates, K_ONE_LANE, SingleLanePlanner().plan(dag));
                    break;
                case ReplayLanes::Costed:
                    if (dag.width() <= 1)
                    {
                        add_distinct(candidates, K_ONE_LANE, SingleLanePlanner().plan(dag));
                        break;
                    }
                    add_distinct(candidates, K_COSTED, costed_lanes(context, graph, queue, dag));
                    add_distinct(candidates, K_EVERY_EDGE, EveryEdgePlanner().plan(dag));
                    add_distinct(candidates, K_ONE_LANE, SingleLanePlanner().plan(dag));
                    break;
            }
            for (const LaneCandidate& candidate : candidates)
                SR_LOG_DEBUG(K_EXECUTION_LOG_CATEGORY,
                             "A plan of {} nodes, {} edges and width {} may be recorded {}: {} edges on {} lanes.",
                             dag.size(), dag.edge_count(), dag.width(), candidate.name, candidate.plan.edge_count(),
                             candidate.plan.lanes);
            return candidates;
        }

    } // namespace Execution
} // namespace SushiRuntime
