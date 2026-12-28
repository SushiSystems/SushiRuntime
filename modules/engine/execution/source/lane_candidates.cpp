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

#include <algorithm>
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
#include <SushiRuntime/report/replay_statistics.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/execution/chain_dag.hpp>
#include <SushiRuntime/execution/costed_lane_planner.hpp>
#include <SushiRuntime/execution/every_edge_planner.hpp>
#include <SushiRuntime/execution/execution_log_category.hpp>
#include <SushiRuntime/execution/fixed_lane_planner.hpp>
#include <SushiRuntime/execution/ledger_node_costs.hpp>
#include <SushiRuntime/execution/replay_cost_source.hpp>
#include <SushiRuntime/execution/replay_price.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/execution/runtime_settings.hpp>
#include <SushiRuntime/execution/single_lane_planner.hpp>
#include <SushiRuntime/execution/wave_node_costs.hpp>

#include "lane_schedule.hpp"

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            using Internal::Graph::Node;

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
             * @brief Returns whether @p a and @p b record the same graph, whatever their lanes are
             *        called.
             */
            bool records_alike(const LanePlan& a, const LanePlan& b) noexcept
            {
                return a.record_order == b.record_order && a.edge_offsets == b.edge_offsets &&
                       a.edge_sources == b.edge_sources && a.opens_idle == b.opens_idle &&
                       a.closes_idle == b.closes_idle;
            }

            /** @brief Appends @p plan to @p candidates unless a candidate records alike. */
            void add_distinct(std::vector<LanePlan>& candidates, LanePlan plan)
            {
                for (const LanePlan& kept : candidates)
                    if (records_alike(kept, plan))
                        return;
                candidates.push_back(std::move(plan));
            }

            /**
             * @brief Returns the candidates of a plan wider than one node whose device costs are
             *        @p costs, the shortest predicted step first.
             */
            std::vector<LanePlan> priced_candidates(const RuntimeSettings& settings,
                                                    const Internal::Graph::CompiledGraph& graph,
                                                    sycl::queue& queue, const ChainDag& dag,
                                                    const ReplayCosts& costs)
            {
                const std::vector<Node*>& order = graph.chain.order;
                const WaveNodeCosts waves(widths_of(order), costs.node_ns,
                                          resident_items(queue.get_device()));
                std::vector<NodeEventRecord> records;
                graph.profiling_ledger.read(records);
                const LedgerNodeCosts measured(records, registrations_of(order), waves);

                std::vector<LanePlan> candidates;
                if (settings.replay_lane_count != 0)
                {
                    candidates.push_back(
                        FixedLanePlanner(settings.replay_lane_count, costs, measured).plan(dag));
                    return candidates;
                }

                const std::vector<double> node_ns = costs_by_position(dag, measured);
                LanePlan costed = CostedLanePlanner(costs, measured).plan(dag);
                // One costed lane is the plan's own lane in another order, so it is not raced.
                if (costed.lanes > 1)
                    candidates.push_back(std::move(costed));
                add_distinct(candidates,
                             with_cheapest_ends(EveryEdgePlanner().plan(dag), node_ns, costs));
                add_distinct(candidates,
                             with_cheapest_ends(SingleLanePlanner().plan(dag), node_ns, costs));
                std::stable_sort(candidates.begin(), candidates.end(),
                                 [](const LanePlan& a, const LanePlan& b)
                                 {
                                     return a.predicted_ns < b.predicted_ns;
                                 });
                if (!settings.replay_race)
                    candidates.resize(1);
                return candidates;
            }

            /** @brief Returns the candidates under ReplayLanes::Costed. */
            std::vector<LanePlan> costed_candidates(RuntimeContext& context,
                                                    const Internal::Graph::CompiledGraph& graph,
                                                    sycl::queue& queue, const ChainDag& dag)
            {
                const RuntimeSettings& settings = context.settings();
                std::vector<LanePlan> candidates;
                if (dag.width() > 1)
                    if (const std::optional<ReplayCosts> costs =
                            context.replay_costs().costs_on(queue))
                        return priced_candidates(settings, graph, queue, dag, *costs);

                candidates.push_back(SingleLanePlanner().plan(dag));
                if (dag.width() > 1 && settings.replay_race && settings.replay_lane_count == 0)
                    add_distinct(candidates, EveryEdgePlanner().plan(dag));
                return candidates;
            }
        } // namespace

        std::vector<LanePlan> lane_candidates(RuntimeContext& context,
                                              const Internal::Graph::CompiledGraph& graph,
                                              sycl::queue& queue)
        {
            SR_ZONE(context.profile_collector(), "chain.lanes");
            const ChainDag dag = ChainDag::of(graph.chain.order);
            std::vector<LanePlan> candidates;
            switch (context.settings().replay_lanes)
            {
                case ReplayLanes::EveryEdge:
                    candidates.push_back(EveryEdgePlanner().plan(dag));
                    break;
                case ReplayLanes::Single:
                    candidates.push_back(SingleLanePlanner().plan(dag));
                    break;
                case ReplayLanes::Costed:
                    candidates = costed_candidates(context, graph, queue, dag);
                    break;
            }
            for (const LanePlan& candidate : candidates)
                SR_LOG_DEBUG(K_EXECUTION_LOG_CATEGORY,
                             "A plan of {} nodes, {} edges and width {} may be recorded {}: {} "
                             "edges on {} lanes, "
                             "{} idle kernels.",
                             dag.size(), dag.edge_count(), dag.width(), name_of(candidate.layout),
                             candidate.edge_count(), candidate.lanes,
                             (candidate.opens_idle ? 1 : 0) + (candidate.closes_idle ? 1 : 0));
            return candidates;
        }

    } // namespace Execution
} // namespace SushiRuntime
