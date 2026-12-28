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
 * @see docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md
 */

#include "probed_replay_costs.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <functional>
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

            /** @brief Launches the probe's kernel on @p slot through @p group. */
            void touch_slot(sycl::handler& group, std::uint32_t* slot)
            {
                group.single_task<ReplayProbeTouch>([slot]() { *slot += 1u; });
            }

            /** @brief Nodes of the shorter probe chain. */
            constexpr std::size_t K_SHORT_CHAIN = 16;

            /** @brief Nodes of the longer probe chain; the two chains' difference gives the node cost. */
            constexpr std::size_t K_LONG_CHAIN = 48;

            /**
             * @brief Branches of the narrower fork and join, the roots or the sinks priced beside
             *        it.
             */
            constexpr std::size_t K_NARROW_FORK = 16;

            /** @brief Branches of the wider fork and join; the two forks give the issue time. */
            constexpr std::size_t K_WIDE_FORK = 128;

            /** @brief Levels of the two-lane lattice, each node of a level after both of the one before. */
            constexpr std::size_t K_LATTICE_DEPTH = 16;

            /** @brief Slots the probe's kernels write, one per node of the largest probe graph. */
            constexpr std::size_t K_SLOTS = K_WIDE_FORK + 2;

            static_assert(K_LONG_CHAIN <= K_SLOTS && 2 * K_LATTICE_DEPTH + 2 <= K_SLOTS,
                          "Every node of a probe graph writes a slot of its own.");

            /** @brief Steps of a shape before it is timed. */
            constexpr std::size_t K_WARM_STEPS = 2;

            /** @brief Steps submitted back to back in one timed sample. */
            constexpr std::size_t K_STEPS_PER_SAMPLE = 8;

            /** @brief Rounds that time each shape once; a shape's time is the median over them. */
            constexpr std::size_t K_ROUNDS = 5;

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
                        auto group = [slot](sycl::handler& h) { touch_slot(h, slot); };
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

            /** @brief Builds one root, @p branches nodes after it and one sink after them. */
            ExecutableGraph fork_and_join(const sycl::queue& queue, std::uint32_t* slots,
                                          std::size_t branches)
            {
                ProbeGraph graph(queue, slots);
                const GraphNode root = graph.touch({});
                std::vector<GraphNode> between;
                for (std::size_t branch = 0; branch < branches; ++branch)
                    between.push_back(graph.touch({root}));
                static_cast<void>(graph.touch(between));
                return graph.finalize();
            }

            /**
             * @brief Builds one root, K_LATTICE_DEPTH levels of two nodes, each after both nodes of
             *        the level before, and one sink.
             */
            ExecutableGraph lattice(const sycl::queue& queue, std::uint32_t* slots)
            {
                ProbeGraph graph(queue, slots);
                std::vector<GraphNode> level{graph.touch({})};
                for (std::size_t depth = 0; depth < K_LATTICE_DEPTH; ++depth)
                {
                    const GraphNode left = graph.touch(level);
                    const GraphNode right = graph.touch(level);
                    level = {left, right};
                }
                static_cast<void>(graph.touch(level));
                return graph.finalize();
            }

            /** @brief Builds K_NARROW_FORK roots and one sink after them. */
            ExecutableGraph many_roots(const sycl::queue& queue, std::uint32_t* slots)
            {
                ProbeGraph graph(queue, slots);
                std::vector<GraphNode> roots;
                for (std::size_t root = 0; root < K_NARROW_FORK; ++root)
                    roots.push_back(graph.touch({}));
                static_cast<void>(graph.touch(roots));
                return graph.finalize();
            }

            /** @brief Builds one root and K_NARROW_FORK sinks after it. */
            ExecutableGraph many_sinks(const sycl::queue& queue, std::uint32_t* slots)
            {
                ProbeGraph graph(queue, slots);
                const GraphNode root = graph.touch({});
                for (std::size_t sink = 0; sink < K_NARROW_FORK; ++sink)
                    static_cast<void>(graph.touch({root}));
                return graph.finalize();
            }

            /** @brief Holds the nanoseconds of one step of each probe shape. */
            struct ProbeTimes
            {
                double one_node = 0.0;    /**< A graph of one node. */
                double short_chain = 0.0; /**< A chain of K_SHORT_CHAIN nodes. */
                double long_chain = 0.0;  /**< A chain of K_LONG_CHAIN nodes. */
                double narrow_fork = 0.0; /**< A fork and join of K_NARROW_FORK branches. */
                double wide_fork = 0.0;   /**< A fork and join of K_WIDE_FORK branches. */
                double lattice = 0.0;     /**< The lattice of K_LATTICE_DEPTH levels. */
                double many_roots = 0.0;  /**< K_NARROW_FORK roots and one sink. */
                double many_sinks = 0.0;  /**< One root and K_NARROW_FORK sinks. */
                double submitted = 0.0;   /**< K_SHORT_CHAIN kernels submitted one by one. */
            };

            /** @brief Names one graph the probe replays and the field its time goes to. */
            struct ProbeShape
            {
                /** @brief Builds the graph; its nodes write the slots given. */
                ExecutableGraph (*build)(const sycl::queue&, std::uint32_t*);
                double ProbeTimes::* time; /**< Where the median of its samples goes. */
            };

            /** @brief Lists the graphs the probe replays; a new one is a row and a field. */
            constexpr ProbeShape K_SHAPES[] = {
                {[](const sycl::queue& queue, std::uint32_t* slots)
                 { return chain_of(queue, slots, 1); },
                 &ProbeTimes::one_node},
                {[](const sycl::queue& queue, std::uint32_t* slots)
                 { return chain_of(queue, slots, K_SHORT_CHAIN); },
                 &ProbeTimes::short_chain},
                {[](const sycl::queue& queue, std::uint32_t* slots)
                 { return chain_of(queue, slots, K_LONG_CHAIN); },
                 &ProbeTimes::long_chain},
                {[](const sycl::queue& queue, std::uint32_t* slots)
                 { return fork_and_join(queue, slots, K_NARROW_FORK); },
                 &ProbeTimes::narrow_fork},
                {[](const sycl::queue& queue, std::uint32_t* slots)
                 { return fork_and_join(queue, slots, K_WIDE_FORK); },
                 &ProbeTimes::wide_fork},
                {lattice, &ProbeTimes::lattice},
                {many_roots, &ProbeTimes::many_roots},
                {many_sinks, &ProbeTimes::many_sinks},
            };

            /** @brief Submits K_SHORT_CHAIN kernels to @p queue one by one. */
            void submit_one_by_one(sycl::queue& queue, std::uint32_t* slots)
            {
                for (std::size_t node = 0; node < K_SHORT_CHAIN; ++node)
                {
                    std::uint32_t* slot = slots + node;
                    static_cast<void>(
                        queue.submit([slot](sycl::handler& h) { touch_slot(h, slot); }));
                }
            }

            /** @brief Holds one step of a shape and the time each round measured for it. */
            struct TimedStep
            {
                std::function<void()> submit; /**< Submits the step to the probe's queue. */
                double ProbeTimes::* time;    /**< Where the median of the samples goes. */
                std::vector<double> samples;  /**< Nanoseconds a step, one a round. */
            };

            /** @brief Records every shape and returns their steps, untimed. */
            std::vector<TimedStep> recorded_steps(sycl::queue& queue, std::uint32_t* slots)
            {
                std::vector<TimedStep> steps;
                for (const ProbeShape& shape : K_SHAPES)
                    steps.push_back({[&queue, graph = shape.build(queue, slots)]() mutable
                                     { GraphExtension::execute_graph(queue, graph); },
                                     shape.time,
                                     {}});
                steps.push_back({[&queue, slots]() { submit_one_by_one(queue, slots); },
                                 &ProbeTimes::submitted,
                                 {}});
                return steps;
            }

            /** @brief Returns the nanoseconds of one of @p count steps submitted back to back. */
            double time_of(sycl::queue& queue, const TimedStep& step, std::size_t count)
            {
                using clock = std::chrono::steady_clock;
                const clock::time_point started = clock::now();
                for (std::size_t at = 0; at < count; ++at)
                    step.submit();
                queue.wait_and_throw();
                const std::chrono::duration<double, std::nano> took = clock::now() - started;
                return took.count() / static_cast<double>(count);
            }

            /** @brief Returns the median of @p samples, which it reorders. */
            double median_of(std::vector<double>& samples)
            {
                const auto middle =
                    samples.begin() + static_cast<std::ptrdiff_t>(samples.size() / 2);
                std::nth_element(samples.begin(), middle, samples.end());
                return *middle;
            }

            /**
             * @brief Times every shape once a round and returns their medians, so a clock that
             *        rises meanwhile raises all of them alike.
             */
            ProbeTimes time_shapes(sycl::queue& queue, std::uint32_t* slots)
            {
                std::vector<TimedStep> steps = recorded_steps(queue, slots);
                for (const TimedStep& step : steps)
                    static_cast<void>(time_of(queue, step, K_WARM_STEPS));
                for (std::size_t round = 0; round < K_ROUNDS; ++round)
                    for (TimedStep& step : steps)
                        step.samples.push_back(time_of(queue, step, K_STEPS_PER_SAMPLE));

                ProbeTimes times;
                // Freed last to first; graphs freed in order slow every launch after them.
                for (; !steps.empty(); steps.pop_back())
                    times.*steps.back().time = median_of(steps.back().samples);
                return times;
            }

            /**
             * @brief Returns the part of @p whole left after @p known, shared by @p parts, at least
             *        zero.
             */
            double share_of(double whole, double known, std::size_t parts) noexcept
            {
                return std::max((whole - known) / static_cast<double>(parts), 0.0);
            }

            /** @brief Returns the costs that give the shapes the times @p times holds. */
            ReplayCosts costs_from(const ProbeTimes& times) noexcept
            {
                ReplayCosts costs;
                costs.launch_ns = times.one_node;
                costs.node_ns = std::max(
                    share_of(times.long_chain, times.short_chain, K_LONG_CHAIN - K_SHORT_CHAIN),
                    1.0);
                costs.gap_ns = share_of(
                    times.short_chain, static_cast<double>(K_SHORT_CHAIN) * costs.node_ns, 1);
                costs.issue_ns =
                    share_of(times.wide_fork, times.narrow_fork, K_WIDE_FORK - K_NARROW_FORK);
                // One node of a level continues the level before; the other waits an edge.
                const double unwaited =
                    costs.gap_ns + static_cast<double>(K_LATTICE_DEPTH + 2) * costs.node_ns;
                costs.edge_ns = share_of(times.lattice, unwaited, K_LATTICE_DEPTH);
                // The narrow fork and join less the node at one end is each of these two graphs.
                const double one_end = times.narrow_fork - costs.node_ns;
                costs.root_ns = share_of(times.many_roots, one_end, K_NARROW_FORK - 1);
                costs.sink_ns = share_of(times.many_sinks, one_end, K_NARROW_FORK - 1);
                costs.submit_ns = times.submitted / static_cast<double>(K_SHORT_CHAIN);
                return costs;
            }

            /**
             * @brief Replays the probe graphs on @p plan_queue's device and returns its costs.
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
                return costs_from(time_shapes(queue, slots.get()));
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
                            "Replay costs on {}: launch {} ns, root {} ns, sink {} ns, gap {} ns, "
                            "node {} ns, "
                            "edge {} ns, issue {} ns; one submission {} ns.",
                            name, whole_ns(measured.launch_ns), whole_ns(measured.root_ns),
                            whole_ns(measured.sink_ns), whole_ns(measured.gap_ns),
                            whole_ns(measured.node_ns), whole_ns(measured.edge_ns),
                            whole_ns(measured.issue_ns), whole_ns(measured.submit_ns));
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
