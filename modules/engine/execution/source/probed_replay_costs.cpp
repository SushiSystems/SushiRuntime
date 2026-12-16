/**************************************************************************/
/* probed_replay_costs.cpp                                                */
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
 * @file probed_replay_costs.cpp
 * @brief Implements ProbedReplayCosts, which measures a device's replay costs once.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#include "probed_replay_costs.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <new>
#include <optional>
#include <string>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/sycl/error_translation.hpp>
#include <SushiRuntime/execution/execution_log_category.hpp>

#include "sycl_graph.hpp"

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
#if SR_HAS_SYCL_GRAPH
            /** @brief Names the probe's kernel, which adds one to its own slot. */
            class ReplayProbeTouch;

            /** @brief Nodes of the shorter probe chain. */
            constexpr std::size_t K_SHORT_CHAIN = 16;

            /** @brief Nodes of the longer probe chain; the two chains' difference gives the node cost. */
            constexpr std::size_t K_LONG_CHAIN = 48;

            /** @brief Branches of the fan-out and the fan-in. */
            constexpr std::size_t K_BRANCHES = 8;

            /** @brief Nodes of each branch of the fan-out and the fan-in. */
            constexpr std::size_t K_BRANCH_LENGTH = 6;

            /** @brief Levels of the two-lane lattice, each node of a level after both of the one before. */
            constexpr std::size_t K_LATTICE_DEPTH = 16;

            /** @brief Slots the probe's kernels write, one per node of the largest probe graph. */
            constexpr std::size_t K_SLOTS = 64;

            /** @brief Replays before a probe graph is timed. */
            constexpr std::size_t K_WARM_REPLAYS = 2;

            /** @brief Replays submitted back to back in one timed sample. */
            constexpr std::size_t K_REPLAYS_PER_SAMPLE = 8;

            /** @brief Timed samples a probe graph's step is the median of. */
            constexpr std::size_t K_SAMPLES = 5;

            /** @brief Frees the probe's slots when it ends. */
            struct SlotsFree
            {
                sycl::queue* queue = nullptr; /**< The queue whose context owns the slots. */

                /** @brief Frees @p slots on the queue's context. */
                void operator()(std::uint32_t* slots) const
                {
                    sycl::free(slots, *queue);
                }
            };

            /** @brief Adds probe graphs' nodes, each writing a slot of its own. */
            class ProbeGraph
            {
                public:
                    /** @brief Starts an empty graph on @p queue's device whose nodes write @p slots. */
                    ProbeGraph(const sycl::queue& queue, std::uint32_t* slots)
                        : graph_(queue.get_context(), queue.get_device()), slots_(slots)
                    {

                    }

                    /** @brief Adds a node after @p after and returns it. */
                    GraphNode touch(const std::vector<GraphNode>& after)
                    {
                        std::uint32_t* slot = slots_ + next_++;
                        auto group = [slot](sycl::handler& h)
                        {
                            h.single_task<ReplayProbeTouch>([slot]() { *slot += 1u; });
                        };
                        if (after.empty())
                            return graph_.add(group);
                        return graph_.add(group, {GraphExtension::property::node::depends_on(after)});
                    }

                    /** @brief Finalizes the graph. */
                    [[nodiscard]] ExecutableGraph finalize() const
                    {
                        return graph_.finalize();
                    }

                private:
                    ModifiableGraph graph_; /**< The graph built. */
                    std::uint32_t* slots_;  /**< The device slots the nodes write. */
                    std::size_t next_ = 0;  /**< The slot the next node writes. */
            };

            /** @brief Builds a chain of @p length nodes. */
            ExecutableGraph chain_of(const sycl::queue& queue, std::uint32_t* slots, std::size_t length)
            {
                ProbeGraph graph(queue, slots);
                std::vector<GraphNode> previous;
                for (std::size_t node = 0; node < length; ++node)
                    previous = {graph.touch(previous)};
                return graph.finalize();
            }

            /** @brief Builds one root followed by K_BRANCHES chains of K_BRANCH_LENGTH nodes. */
            ExecutableGraph fan_out(const sycl::queue& queue, std::uint32_t* slots)
            {
                ProbeGraph graph(queue, slots);
                const GraphNode root = graph.touch({});
                for (std::size_t branch = 0; branch < K_BRANCHES; ++branch)
                {
                    std::vector<GraphNode> previous{root};
                    for (std::size_t node = 0; node < K_BRANCH_LENGTH; ++node)
                        previous = {graph.touch(previous)};
                }
                return graph.finalize();
            }

            /** @brief Builds K_BRANCHES chains of K_BRANCH_LENGTH nodes followed by one join. */
            ExecutableGraph fan_in(const sycl::queue& queue, std::uint32_t* slots)
            {
                ProbeGraph graph(queue, slots);
                std::vector<GraphNode> ends;
                for (std::size_t branch = 0; branch < K_BRANCHES; ++branch)
                {
                    std::vector<GraphNode> previous;
                    for (std::size_t node = 0; node < K_BRANCH_LENGTH; ++node)
                        previous = {graph.touch(previous)};
                    ends.push_back(previous.front());
                }
                static_cast<void>(graph.touch(ends));
                return graph.finalize();
            }

            /** @brief Builds K_LATTICE_DEPTH levels of two nodes, each after both nodes of the level before. */
            ExecutableGraph lattice(const sycl::queue& queue, std::uint32_t* slots)
            {
                ProbeGraph graph(queue, slots);
                std::vector<GraphNode> level;
                for (std::size_t depth = 0; depth < K_LATTICE_DEPTH; ++depth)
                {
                    const GraphNode left = graph.touch(level);
                    const GraphNode right = graph.touch(level);
                    level = {left, right};
                }
                return graph.finalize();
            }

            /** @brief Returns the median nanoseconds of one replay of @p graph, replays back to back. */
            double timed(sycl::queue& queue, ExecutableGraph graph)
            {
                using clock = std::chrono::steady_clock;
                for (std::size_t replay = 0; replay < K_WARM_REPLAYS; ++replay)
                    GraphExtension::execute_graph(queue, graph);
                queue.wait_and_throw();

                std::vector<double> samples;
                samples.reserve(K_SAMPLES);
                for (std::size_t sample = 0; sample < K_SAMPLES; ++sample)
                {
                    const clock::time_point started = clock::now();
                    for (std::size_t replay = 0; replay < K_REPLAYS_PER_SAMPLE; ++replay)
                        GraphExtension::execute_graph(queue, graph);
                    queue.wait_and_throw();
                    const std::chrono::duration<double, std::nano> took = clock::now() - started;
                    samples.push_back(took.count() / static_cast<double>(K_REPLAYS_PER_SAMPLE));
                }
                std::nth_element(samples.begin(), samples.begin() + K_SAMPLES / 2, samples.end());
                return samples[K_SAMPLES / 2];
            }

            /**
             * @brief Replays the probe graphs on @p device and fits the costs to their steps.
             * @throws What allocating, recording, finalizing or replaying throws.
             */
            ReplayCosts probe(const sycl::queue& plan_queue)
            {
                sycl::queue queue(plan_queue.get_context(), plan_queue.get_device(),
                                  sycl::property_list{sycl::property::queue::in_order{}});
                const std::unique_ptr<std::uint32_t, SlotsFree> slots(
                    sycl::malloc_device<std::uint32_t>(K_SLOTS, queue), SlotsFree{&queue});
                if (!slots)
                    throw std::bad_alloc();
                queue.memset(slots.get(), 0, K_SLOTS * sizeof(std::uint32_t)).wait_and_throw();

                const double single = timed(queue, chain_of(queue, slots.get(), 1));
                const double short_chain = timed(queue, chain_of(queue, slots.get(), K_SHORT_CHAIN));
                const double long_chain = timed(queue, chain_of(queue, slots.get(), K_LONG_CHAIN));
                const double out = timed(queue, fan_out(queue, slots.get()));
                const double in = timed(queue, fan_in(queue, slots.get()));
                const double grid = timed(queue, lattice(queue, slots.get()));

                const double branches = static_cast<double>(K_BRANCHES);
                const double depth = static_cast<double>(K_LATTICE_DEPTH);
                ReplayCosts costs;
                costs.launch_ns = single;
                costs.node_ns = std::max((long_chain - short_chain) / static_cast<double>(K_LONG_CHAIN - K_SHORT_CHAIN), 1.0);
                const double constant = std::max(short_chain - static_cast<double>(K_SHORT_CHAIN) * costs.node_ns, 0.0);
                // The fan-out's excess is edge + (W - 1) lane; the lattice's is (D - 1) edge + lane.
                const double out_excess = out - constant - static_cast<double>(K_BRANCH_LENGTH + 1) * costs.node_ns;
                const double grid_excess = grid - constant - depth * costs.node_ns;
                const double lane = ((depth - 1.0) * out_excess - grid_excess) / ((depth - 1.0) * (branches - 1.0) - 1.0);
                costs.lane_ns = std::max(lane, 0.0);
                costs.edge_ns = std::max(out_excess - (branches - 1.0) * costs.lane_ns, 0.0);
                costs.join_ns = std::max((in - out) / (branches - 1.0), 0.0);
                return costs;
            }
#endif // SR_HAS_SYCL_GRAPH

            /** @brief Returns @p nanoseconds rounded to a whole count, for a log record. */
            [[maybe_unused]] std::int64_t whole_ns(double nanoseconds) noexcept
            {
                return std::llround(nanoseconds);
            }
        } // namespace

        ProbedReplayCosts::ProbedReplayCosts(Profile::Collector& collector) noexcept : collector_(collector)
        {

        }

        std::optional<ReplayCosts> ProbedReplayCosts::costs_on(sycl::queue& queue)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const sycl::device device = queue.get_device();
            for (const Probed& probed : probed_)
                if (probed.device == device)
                    return probed.costs;

            Probed probed{device, std::nullopt};
#if SR_HAS_SYCL_GRAPH
            SR_ZONE(collector_, "chain.probe_costs");
            ReplayCosts measured;
            const Result<void> ran = SYCL::translate_exceptions([&queue, &measured]() { measured = probe(queue); });
            const std::string name = device.get_info<sycl::info::device::name>();
            if (ran)
            {
                probed.costs = measured;
                SR_LOG_INFO(K_EXECUTION_LOG_CATEGORY,
                            "Replay costs on {}: launch {} ns, node {} ns, edge {} ns, lane {} ns, join {} ns.",
                            name, whole_ns(measured.launch_ns), whole_ns(measured.node_ns),
                            whole_ns(measured.edge_ns), whole_ns(measured.lane_ns), whole_ns(measured.join_ns));
            }
            else
                SR_LOG_WARN(K_EXECUTION_LOG_CATEGORY,
                            "The replay cost probe failed on {}: {}; plans replayed on it are recorded on one lane.",
                            name, ran.error().message);
#else
            static_cast<void>(collector_);
#endif
            probed_.push_back(probed);
            return probed.costs;
        }

    } // namespace Execution
} // namespace SushiRuntime
