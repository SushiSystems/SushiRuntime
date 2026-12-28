/**************************************************************************/
/* replay_price.cpp                                                       */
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
 * @file replay_price.cpp
 * @brief Implements the predicted step time of a recorded plan and the choice of its idle kernels.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md
 */

#include <SushiRuntime/execution/replay_price.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <queue>
#include <tuple>
#include <utility>
#include <vector>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/span.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            /** @brief Marks a node that continues none of its sources. */
            constexpr std::uint32_t K_NO_SOURCE = static_cast<std::uint32_t>(-1);

            /** @brief Holds the kept edges of a plan grouped by the node they leave. */
            struct Successors
            {
                    /** @brief Node v's successors are at [offsets[v], offsets[v + 1]). */
                    std::vector<std::size_t> offsets;
                    /** @brief Successor positions, grouped by node. */
                    std::vector<std::uint32_t> nodes;

                    /**
                     * @brief Returns the positions of the nodes the kept edges of @p node enter.
                     */
                    [[nodiscard]] span<const std::uint32_t> of(std::size_t node) const noexcept
                    {
                        return span<const std::uint32_t>(nodes.data() + offsets[node],
                                                         offsets[node + 1] - offsets[node]);
                    }
            };

            /** @brief Groups the kept edges of @p plan by the node they leave. */
            Successors successors_of(const LanePlan& plan)
            {
                const std::size_t nodes = plan.lane_of.size();
                Successors successors;
                successors.offsets.assign(nodes + 1, 0);
                for (const std::uint32_t source : plan.edge_sources)
                    ++successors.offsets[source + 1];
                for (std::size_t node = 0; node < nodes; ++node)
                    successors.offsets[node + 1] += successors.offsets[node];
                successors.nodes.resize(plan.edge_sources.size());
                std::vector<std::size_t> next(successors.offsets.begin(),
                                              successors.offsets.end() - 1);
                for (std::size_t node = 0; node < nodes; ++node)
                    for (const std::uint32_t source : plan.sources_of(node))
                        successors.nodes[next[source]++] = static_cast<std::uint32_t>(node);
                return successors;
            }

            /** @brief Runs a plan's nodes on a modelled device, each as soon as it may start. */
            class DeviceTimeline
            {
                public:
                    /** @brief Sets up the run of @p plan; every argument outlives this object. */
                    DeviceTimeline(const LanePlan& plan, const std::vector<double>& node_ns,
                                   const ReplayCosts& costs)
                        : plan_(plan),
                          node_ns_(node_ns),
                          costs_(costs),
                          successors_(successors_of(plan)),
                          rank_of_(plan.lane_of.size(), 0),
                          waits_for_(plan.lane_of.size(), 0),
                          finish_ns_(plan.lane_of.size(), 0.0),
                          is_continued_(plan.lane_of.size(), false)
                    {
                        for (std::size_t rank = 0; rank < plan.record_order.size(); ++rank)
                            rank_of_[plan.record_order[rank]] = static_cast<std::uint32_t>(rank);
                    }

                    /** @brief Returns when the last node, or the closing idle kernel, finishes. */
                    [[nodiscard]] double makespan_ns()
                    {
                        release_roots();
                        double last_ns = 0.0;
                        while (!ready_.empty())
                        {
                            const auto [ready_ns, rank, node] = ready_.top();
                            ready_.pop();
                            finish_ns_[node] = start_ns(ready_ns) + node_ns_[node];
                            last_ns = std::max(last_ns, finish_ns_[node]);
                            for (const std::uint32_t successor : successors_.of(node))
                                if (--waits_for_[successor] == 0)
                                    ready_.emplace(ready_after_sources(successor),
                                                   rank_of_[successor], successor);
                        }
                        return plan_.closes_idle ? start_ns(ready_after_sinks()) + costs_.node_ns
                                                 : last_ns;
                    }

                private:
                    /**
                     * @brief Orders the nodes that may start by the time they may, then by
                     *        recording order.
                     */
                    using Ready = std::tuple<double, std::uint32_t, std::uint32_t>;

                    /**
                     * @brief Returns when a node ready at @p ready_ns starts, and takes that start.
                     */
                    double start_ns(double ready_ns) noexcept
                    {
                        const double started_ns = std::max(ready_ns, free_ns_);
                        free_ns_ = started_ns + costs_.issue_ns;
                        return started_ns;
                    }

                    /**
                     * @brief Counts what each node waits for and readies the roots, after the
                     *        opening kernel.
                     */
                    void release_roots()
                    {
                        const double opened_ns =
                            plan_.opens_idle ? start_ns(0.0) + costs_.node_ns : 0.0;
                        bool is_first = true;
                        for (const std::uint32_t node : plan_.record_order)
                        {
                            waits_for_[node] = plan_.sources_of(node).size();
                            if (waits_for_[node] != 0)
                                continue;
                            const bool waits = plan_.opens_idle && !is_first;
                            ready_.emplace(opened_ns + (waits ? costs_.edge_ns : 0.0),
                                           rank_of_[node], node);
                            is_first = false;
                        }
                    }

                    /**
                     * @brief Returns when @p node, whose sources all finished, may start: right
                     *        after the latest one no node continues yet, and an edge after each
                     *        other one.
                     */
                    double ready_after_sources(std::uint32_t node)
                    {
                        const span<const std::uint32_t> sources = plan_.sources_of(node);
                        std::uint32_t own = K_NO_SOURCE;
                        for (const std::uint32_t source : sources)
                            if (!is_continued_[source] &&
                                (own == K_NO_SOURCE || finish_ns_[source] > finish_ns_[own]))
                                own = source;
                        double ready_ns = 0.0;
                        for (const std::uint32_t source : sources)
                            ready_ns =
                                std::max(ready_ns, finish_ns_[source] +
                                                       (source == own ? 0.0 : costs_.edge_ns));
                        if (own != K_NO_SOURCE)
                            is_continued_[own] = true;
                        return ready_ns;
                    }

                    /**
                     * @brief Returns when the closing kernel may start, which continues the sink
                     *        that finished last.
                     */
                    [[nodiscard]] double ready_after_sinks() const
                    {
                        const std::vector<std::uint32_t> sinks = plan_.sinks();
                        double last_ns = 0.0;
                        double before_ns = 0.0;
                        for (const std::uint32_t sink : sinks)
                        {
                            before_ns = std::max(before_ns, std::min(last_ns, finish_ns_[sink]));
                            last_ns = std::max(last_ns, finish_ns_[sink]);
                        }
                        return sinks.size() > 1 ? std::max(last_ns, before_ns + costs_.edge_ns)
                                                : last_ns;
                    }

                    const LanePlan& plan_; /**< The plan run. */
                    /** @brief The cost of each node, by position. */
                    const std::vector<double>& node_ns_;
                    const ReplayCosts& costs_; /**< The device's costs. */
                    Successors successors_;    /**< The kept edges by the node they leave. */
                    /** @brief Each node's place in the recording order. */
                    std::vector<std::uint32_t> rank_of_;
                    /** @brief Sources of each node that have not finished. */
                    std::vector<std::size_t> waits_for_;
                    std::vector<double> finish_ns_; /**< When each node finishes. */
                    /** @brief Whether a node already continues each node. */
                    std::vector<bool> is_continued_;
                    double free_ns_ = 0.0; /**< When the device may start its next node. */
                    /** @brief Nodes that may start. */
                    std::priority_queue<Ready, std::vector<Ready>, std::greater<Ready>> ready_;
            };

            /** @brief Returns how many of @p count follow the first. */
            double past_first(std::size_t count) noexcept
            {
                return count > 1 ? static_cast<double>(count - 1) : 0.0;
            }

            /**
             * @brief Returns what the roots and the sinks of @p plan past the first add to a step.
             */
            double ends_ns(const LanePlan& plan, const ReplayCosts& costs)
            {
                const std::size_t roots = plan.opens_idle ? 1 : plan.root_count();
                const std::size_t sinks = plan.closes_idle ? 1 : plan.sinks().size();
                return std::max(costs.root_ns * past_first(roots),
                                costs.sink_ns * past_first(sinks));
            }
        } // namespace

        double replay_price_ns(const LanePlan& plan, const std::vector<double>& node_ns,
                               const ReplayCosts& costs)
        {
            SR_ASSERT(node_ns.size() == plan.lane_of.size(),
                      "A priced plan has one cost per node.");
            const double device_ns =
                costs.gap_ns + DeviceTimeline(plan, node_ns, costs).makespan_ns();
            return std::max(costs.launch_ns, device_ns) + ends_ns(plan, costs);
        }

        LanePlan with_cheapest_ends(LanePlan plan, const std::vector<double>& node_ns,
                                    const ReplayCosts& costs)
        {
            const bool may_open = plan.root_count() > 1;
            const bool may_close = plan.sinks().size() > 1;
            bool opens = false;
            bool closes = false;
            double lowest_ns = 0.0;
            bool is_priced = false;
            // Fewer kernels come first, and only a strictly lower price takes more.
            for (const auto& [open, close] : {std::pair{false, false}, std::pair{true, false},
                                              std::pair{false, true}, std::pair{true, true}})
            {
                if ((open && !may_open) || (close && !may_close))
                    continue;
                plan.opens_idle = open;
                plan.closes_idle = close;
                const double price_ns = replay_price_ns(plan, node_ns, costs);
                if (is_priced && price_ns >= lowest_ns)
                    continue;
                is_priced = true;
                lowest_ns = price_ns;
                opens = open;
                closes = close;
            }
            plan.opens_idle = opens;
            plan.closes_idle = closes;
            plan.predicted_ns = lowest_ns;
            return plan;
        }

    } // namespace Internal::Execution
} // namespace SushiRuntime
