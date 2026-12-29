/**************************************************************************/
/* test_replay.cpp                                                        */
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
 * @file test_replay.cpp
 * @brief Tests that a graph which allows a replay leaves the bytes of layer 1, and which layer runs it.
 * @see tests/surface/api/graph/plumbing/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiLog/log/log_level.hpp>
#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/device_index.hpp>
#include <SushiRuntime/api/data/state.hpp>
#include <SushiRuntime/api/graph/access.hpp>
#include <SushiRuntime/api/graph/bound_operands.hpp>
#include <SushiRuntime/api/graph/dynamic_graph.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/api/runtime/advanced_controls.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/runtime/runtime_config.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>
#include <SushiRuntime/api/vocabulary/dynamic.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/execution/chain_replay.hpp>
#include <SushiRuntime/machine/replay_lanes.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>
#include <SushiRuntime/report/run_report.hpp>
#include <SushiRuntime/test_runner/log_capture.hpp>

#include "run_recorder.hpp"
#include "support/runtime_environment.hpp"

using namespace SushiRuntime;

/** @brief Tests that a graph which allows a replay leaves the bytes of layer 1, and which layer runs it. */
namespace ReplayTests
{
    namespace
    {
        /** @brief Names the element type of every buffer here; unsigned, so overflow wraps. */
        using Word = std::uint32_t;

        constexpr std::size_t K_N = 256;
        constexpr std::size_t K_MAX_BASE = 7;
        constexpr std::size_t K_STEPS = 24;
        constexpr std::size_t K_RUNS = 3;

        /** @brief Counts more steps than a recording keeps copies of its windows in flight. */
        constexpr std::size_t K_LONG_RUN = 100;

        /** @brief Counts the nodes a launch of several steps records at most by default. */
        const std::size_t K_LAUNCH_NODES = RuntimeConfig{}.replay_launch_nodes;

        /** @brief Counts the steps of one launch of a one-node plan and three more. */
        const std::size_t K_LAUNCH_AND_THREE = K_LAUNCH_NODES + 3;

        constexpr DynamicGraph::RegionKey K_KEY_FIXED = 10;
        constexpr DynamicGraph::RegionKey K_KEY_WINDOW = 20;
        constexpr DynamicGraph::RegionKey K_KEY_COUNTED = 30;
        constexpr DynamicGraph::RegionKey K_KEY_LATE = 40;

        /** @brief Holds the calls of one workload's per-step providers, one count per provider. */
        struct StepControls
        {
            std::size_t when_calls = 0;  /**< Calls of the enabled provider. */
            std::size_t count_calls = 0; /**< Calls of the count provider. */
            std::size_t base_calls = 0;  /**< Calls of the base provider. */
        };

        /**
         * @brief Returns a window whose enabled flag, count and base change at every step.
         * @param controls Outlives every run of the node the window is recorded on.
         */
        Dynamic changing_window(StepControls& controls)
        {
            Dynamic window = when([&controls] { return (controls.when_calls++ % 3) != 2; });
            window.sized([&controls] { return (controls.count_calls++ * 37 + 5) % (K_N - K_MAX_BASE + 1); });
            window.based_at([&controls] { return controls.base_calls++ % (K_MAX_BASE + 1); });
            return window;
        }

        /** @brief Returns a buffer of K_N words seeded with their index. */
        Buffer<Word> seeded(Runtime& rt)
        {
            Buffer<Word> buffer = rt.buffer<Word>(K_N).value();
            for (std::size_t i = 0; i < K_N; ++i)
                buffer[i] = static_cast<Word>(i);
            return buffer;
        }

        /** @brief Returns a copy of a buffer's words. */
        std::vector<Word> words_of(const Buffer<Word>& buffer)
        {
            std::vector<Word> copied(K_N);
            for (std::size_t i = 0; i < K_N; ++i)
                copied[i] = buffer[i];
            return copied;
        }

        /** @brief Records a fixed kernel that folds each word of @p acc with its index. */
        template <class Builder>
        void record_fixed(Builder& builder, Buffer<Word>& acc)
        {
            Word* p = acc.data();
            builder.add(K_N, Reads{}, Writes(acc),
                        [p](std::size_t i) { p[i] = p[i] * 3u + static_cast<Word>(i) + 1u; });
        }

        /** @brief Records a late-bound kernel whose window changes at every step. */
        template <class Builder>
        void record_window(Builder& builder, Buffer<Word>& acc, Buffer<Word>& out, StepControls& controls)
        {
            const Word* a = acc.data();
            Word* o = out.data();
            builder.add_dynamic(changing_window(controls), K_N, Reads(acc), Writes(out),
                                [a, o](std::size_t i) { o[i] = o[i] * 7u + a[i]; });
        }

        /**
         * @brief Returns the layer an opted-in plan runs on here: a replay where replays_on() admits
         *        device 0, as the run itself decides, else a chain.
         */
        ExecutionLayer replay_layer(Runtime& rt)
        {
            const sycl::device device = rt.advanced().queue(DeviceIndex{0}).get_device();
            return SushiRuntime::Internal::Execution::replays_on(device) ? ExecutionLayer::Replay
                                                                          : ExecutionLayer::Chain;
        }

        /** @brief Returns how many records of a capture hold @p text in their message. */
        std::size_t count_messages(const TestRunner::LogCapture& capture, const std::string& text)
        {
            std::size_t count = 0;
            for (const TestRunner::CapturedRecord& record : capture.records())
                if (record.message.find(text) != std::string::npos)
                    ++count;
            return count;
        }

        /** @brief Owns a Graph of a fixed kernel and a late-bound kernel, with or without a replay. */
        class GraphWorkload final
        {
            public:
                /** @brief Records the two kernels on fresh seeded buffers. */
                GraphWorkload(Runtime& rt, bool replay)
                    : acc_(seeded(rt)), out_(seeded(rt)), graph_(rt.graph())
                {
                    record_fixed(graph_, acc_);
                    record_window(graph_, acc_, out_, controls_);
                    graph_.allow_replay(replay);
                }

                GraphWorkload(const GraphWorkload&) = delete;
                GraphWorkload& operator=(const GraphWorkload&) = delete;
                GraphWorkload(GraphWorkload&&) = delete;
                GraphWorkload& operator=(GraphWorkload&&) = delete;
                ~GraphWorkload() = default;

                /** @brief Runs @p steps steps and returns the layer the report names. */
                ExecutionLayer run(std::size_t steps) { return graph_.run(steps).value().layer; }

                /** @brief Returns both buffers' words, the accumulator first. */
                std::vector<Word> image() const
                {
                    std::vector<Word> words = words_of(acc_);
                    const std::vector<Word> out = words_of(out_);
                    words.insert(words.end(), out.begin(), out.end());
                    return words;
                }

            private:
                Buffer<Word> acc_;      /**< Written by the fixed kernel, read by the window. */
                Buffer<Word> out_;      /**< Written by the window. */
                StepControls controls_; /**< The window's providers; the graph reads them by reference. */
                Graph graph_;           /**< Last, so it is destroyed before what it reads. */
        };

        /** @brief Owns a DynamicGraph of the same two kernels in two regions, on the chain, with or without a replay. */
        class DynamicWorkload final
        {
            public:
                /** @brief Records the two kernels on fresh seeded buffers, each in its own region. */
                DynamicWorkload(Runtime& rt, bool replay)
                    : acc_(seeded(rt)), out_(seeded(rt)), world_(rt.dynamic_graph())
                {
                    record_fixed(world_.region(K_KEY_FIXED), acc_);
                    record_window(world_.region(K_KEY_WINDOW), acc_, out_, controls_);
                    world_.allow_chain(true);
                    world_.allow_replay(replay);
                }

                DynamicWorkload(const DynamicWorkload&) = delete;
                DynamicWorkload& operator=(const DynamicWorkload&) = delete;
                DynamicWorkload(DynamicWorkload&&) = delete;
                DynamicWorkload& operator=(DynamicWorkload&&) = delete;
                ~DynamicWorkload() = default;

                /** @brief Runs @p steps steps and returns the layer the report names. */
                ExecutionLayer run(std::size_t steps) { return world_.run(steps).value().layer; }

                /** @brief Returns both buffers' words, the accumulator first. */
                std::vector<Word> image() const
                {
                    std::vector<Word> words = words_of(acc_);
                    const std::vector<Word> out = words_of(out_);
                    words.insert(words.end(), out.begin(), out.end());
                    return words;
                }

            private:
                Buffer<Word> acc_;      /**< Written by the fixed kernel, read by the window. */
                Buffer<Word> out_;      /**< Written by the window. */
                StepControls controls_; /**< The window's providers; the graph reads them by reference. */
                DynamicGraph world_;    /**< Last, so it is destroyed before what it reads. */
        };

        /** @brief Owns a Graph of the fixed kernel, whose replay runs several steps a launch. */
        class FixedWorkload final
        {
            public:
                /** @brief Records the kernel on a fresh seeded buffer. */
                FixedWorkload(Runtime& rt, bool replay) : acc_(seeded(rt)), graph_(rt.graph())
                {
                    record_fixed(graph_, acc_);
                    graph_.allow_replay(replay);
                }

                FixedWorkload(const FixedWorkload&) = delete;
                FixedWorkload& operator=(const FixedWorkload&) = delete;
                FixedWorkload(FixedWorkload&&) = delete;
                FixedWorkload& operator=(FixedWorkload&&) = delete;
                ~FixedWorkload() = default;

                /** @brief Runs @p steps steps and returns the layer the report names. */
                ExecutionLayer run(std::size_t steps) { return graph_.run(steps).value().layer; }

                /**
                 * @brief Adds a kernel that folds @p word into @p out, and a hook that writes
                 *        @p word before each step.
                 */
                void add_hooked_kernel(Buffer<Word>& word, Buffer<Word>& out)
                {
                    const Word* w = word.data();
                    Word* o = out.data();
                    graph_.add(K_N, Reads(word), Writes(out),
                               [w, o](std::size_t i) { o[i] = o[i] * 5u + w[0]; });
                    Word* written = word.data();
                    graph_.before_each_step([written](std::size_t finished_steps)
                    {
                        written[0] = static_cast<Word>(finished_steps * 11u + 1u);
                    });
                }

                /** @brief Returns the accumulator's words. */
                std::vector<Word> image() const { return words_of(acc_); }

            private:
                Buffer<Word> acc_; /**< Written by the fixed kernel. */
                Graph graph_;      /**< Last, so it is destroyed before what it reads. */
        };

        /** @brief Returns a buffer of K_N zero words. */
        Buffer<Word> zeroed(Runtime& rt)
        {
            Buffer<Word> buffer = rt.buffer<Word>(K_N).value();
            for (std::size_t i = 0; i < K_N; ++i)
                buffer[i] = 0u;
            return buffer;
        }

        /** @brief Asserts two images hold the same bytes. */
        void expect_same_bytes(const std::vector<Word>& expected, const std::vector<Word>& actual, std::size_t run)
        {
            ASSERT_EQ(expected.size(), actual.size());
            EXPECT_EQ(std::memcmp(expected.data(), actual.data(), expected.size() * sizeof(Word)), 0)
                << "the replayed bytes differ from layer 1's after run " << run;
        }

        /** @brief Counts the branches of the wide workload. */
        constexpr std::size_t K_BRANCHES = 4;

        /** @brief Counts the nodes of each branch of the wide workload. */
        constexpr std::size_t K_BRANCH_NODES = 3;

        /** @brief Counts more steps than a race of the wide workload's layouts takes. */
        constexpr std::size_t K_RACE_STEPS = 200;

        /**
         * @brief Owns a Graph of K_BRANCHES independent chains of K_BRANCH_NODES kernels and a join
         *        that folds every branch into one buffer, with or without a replay.
         */
        class WideWorkload final
        {
            public:
                /** @brief Records the branches and the join on fresh seeded buffers of @p rt. */
                WideWorkload(Runtime& rt, bool replay) : out_(seeded(rt)), graph_(rt.graph())
                {
                    for (std::size_t branch = 0; branch < K_BRANCHES; ++branch)
                        branches_.push_back(seeded(rt));
                    for (std::size_t branch = 0; branch < K_BRANCHES; ++branch)
                        for (std::size_t node = 0; node < K_BRANCH_NODES; ++node)
                        {
                            Word* p = branches_[branch].data();
                            const Word added = static_cast<Word>(branch * K_BRANCH_NODES + node + 1);
                            graph_.add(K_N, Reads{}, Writes(branches_[branch]),
                                       [p, added](std::size_t i) { p[i] = p[i] * 3u + added; });
                        }
                    const Word* b0 = branches_[0].data();
                    const Word* b1 = branches_[1].data();
                    const Word* b2 = branches_[2].data();
                    const Word* b3 = branches_[3].data();
                    Word* o = out_.data();
                    graph_.add(K_N, Reads(branches_[0], branches_[1], branches_[2], branches_[3]), Writes(out_),
                               [b0, b1, b2, b3, o](std::size_t i)
                               {
                                   o[i] = o[i] * 7u + b0[i] + 2u * b1[i] + 3u * b2[i] + 5u * b3[i];
                               });
                    graph_.allow_replay(replay);
                }

                WideWorkload(const WideWorkload&) = delete;
                WideWorkload& operator=(const WideWorkload&) = delete;
                WideWorkload(WideWorkload&&) = delete;
                WideWorkload& operator=(WideWorkload&&) = delete;
                ~WideWorkload() = default;

                /** @brief Runs @p steps steps and returns the layer the report names. */
                ExecutionLayer run(std::size_t steps) { return report(steps).layer; }

                /** @brief Runs @p steps steps and returns the report. */
                RunReport report(std::size_t steps) { return graph_.run(steps).value(); }

                /** @brief Returns every branch's words, then the join's. */
                std::vector<Word> image() const
                {
                    std::vector<Word> words;
                    for (const Buffer<Word>& branch : branches_)
                    {
                        const std::vector<Word> branch_words = words_of(branch);
                        words.insert(words.end(), branch_words.begin(), branch_words.end());
                    }
                    const std::vector<Word> out = words_of(out_);
                    words.insert(words.end(), out.begin(), out.end());
                    return words;
                }

            private:
                std::vector<Buffer<Word>> branches_; /**< Each branch's buffer, which the join reads. */
                Buffer<Word> out_;                   /**< Written by the join. */
                Graph graph_;                        /**< Last, so it is destroyed before what it reads. */
        };

        /**
         * @brief Owns a Graph cleared and recorded again before each run, whose kernel captures the
         *        run's index, so a reused plan rebinds work whose captures change.
         */
        class RerecordedWorkload final
        {
            public:
                /** @brief Seeds the accumulator on @p rt; nothing is recorded before the first run. */
                RerecordedWorkload(Runtime& rt, bool replay) : acc_(seeded(rt)), graph_(rt.graph()), replay_(replay)
                {

                }

                RerecordedWorkload(const RerecordedWorkload&) = delete;
                RerecordedWorkload& operator=(const RerecordedWorkload&) = delete;
                RerecordedWorkload(RerecordedWorkload&&) = delete;
                RerecordedWorkload& operator=(RerecordedWorkload&&) = delete;
                ~RerecordedWorkload() = default;

                /**
                 * @brief Clears the graph, records two kernels that capture a value of @p index, and
                 *        runs K_STEPS steps; returns the layer the report names.
                 */
                ExecutionLayer run(std::size_t index)
                {
                    graph_.clear();
                    Word* p = acc_.data();
                    const Word captured = static_cast<Word>(index * 13u + 1u);
                    graph_.add(K_N, Reads{}, Writes(acc_),
                               [p, captured](std::size_t i) { p[i] = p[i] * 3u + captured; });
                    graph_.add(K_N, Reads{}, Writes(acc_),
                               [p, captured](std::size_t i) { p[i] = p[i] + captured * static_cast<Word>(i); });
                    graph_.allow_replay(replay_);
                    return graph_.run(K_STEPS).value().layer;
                }

                /** @brief Returns the accumulator's words. */
                std::vector<Word> image() const { return words_of(acc_); }

            private:
                Buffer<Word> acc_; /**< Written by both kernels. */
                Graph graph_;      /**< Last, so it is destroyed before what it reads. */
                bool replay_;      /**< Whether each recording allows a replay. */
        };

        /**
         * @brief Owns a Graph of two independent raw command groups whose bodies read their buffer
         *        through bound_operands(), with or without a replay.
         */
        class BoundWorkload final
        {
            public:
                /** @brief Records the two command groups on fresh seeded buffers. */
                BoundWorkload(Runtime& rt, bool replay)
                    : left_(seeded(rt)), right_(seeded(rt)), graph_(rt.graph())
                {
                    record_bound(left_, 3u);
                    record_bound(right_, 5u);
                    graph_.allow_replay(replay);
                }

                BoundWorkload(const BoundWorkload&) = delete;
                BoundWorkload& operator=(const BoundWorkload&) = delete;
                BoundWorkload(BoundWorkload&&) = delete;
                BoundWorkload& operator=(BoundWorkload&&) = delete;
                ~BoundWorkload() = default;

                /** @brief Runs @p steps steps and returns the layer the report names. */
                ExecutionLayer run(std::size_t steps) { return graph_.run(steps).value().layer; }

                /** @brief Returns both buffers' words, the left one first. */
                std::vector<Word> image() const
                {
                    std::vector<Word> words = words_of(left_);
                    const std::vector<Word> right = words_of(right_);
                    words.insert(words.end(), right.begin(), right.end());
                    return words;
                }

            private:
                /** @brief Records a command group that folds each word of @p acc with @p factor. */
                void record_bound(Buffer<Word>& acc, Word factor)
                {
                    graph_.recorder().raw_kernel(
                        Access(Reads{}, Writes(acc)), {acc.handle()}, [factor](sycl::handler& h)
                        {
                            Word* p = bound_operands().at<Word>(0).address;
                            h.parallel_for(sycl::range<1>(K_N), [p, factor](sycl::id<1> i)
                            {
                                p[i[0]] = p[i[0]] * factor + static_cast<Word>(i[0]) + 1u;
                            });
                        });
                }

                Buffer<Word> left_;  /**< Written by the first command group. */
                Buffer<Word> right_; /**< Written by the second command group. */
                Graph graph_;        /**< Last, so it is destroyed before what it reads. */
        };

        /** @brief Returns a body whose second kernel folds each word its first one folded. */
        auto folds_twice(Word* p, Word factor)
        {
            return [p, factor](sycl::queue& queue, const std::vector<sycl::event>& after)
            {
                const sycl::event first = queue.submit([&after, p, factor](sycl::handler& h)
                {
                    h.depends_on(after);
                    h.parallel_for(sycl::range<1>(K_N),
                                   [p, factor](sycl::id<1> i)
                                   {
                                       p[i[0]] *= factor;
                                   });
                });
                return queue.submit([&first, p](sycl::handler& h)
                {
                    h.depends_on(first);
                    h.parallel_for(sycl::range<1>(K_N),
                                   [p](sycl::id<1> i) { p[i[0]] += static_cast<Word>(i[0]) + 1u; });
                });
            };
        }

        /** @brief Returns a body that folds both read buffers into @p o. */
        auto adds_both(const Word* l, const Word* r, Word* o)
        {
            return [l, r, o](sycl::queue& queue, const std::vector<sycl::event>& after)
            {
                return queue.submit([&after, l, r, o](sycl::handler& h)
                {
                    h.depends_on(after);
                    h.parallel_for(sycl::range<1>(K_N), [l, r, o](sycl::id<1> i)
                    {
                        o[i[0]] = o[i[0]] * 7u + l[i[0]] + 2u * r[i[0]];
                    });
                });
            };
        }

        /**
         * @brief Owns a Graph of task bodies that submit two kernels each, one after the other: two
         *        bodies no dependency orders, then one that reads both buffers.
         */
        class BodyWorkload final
        {
            public:
                /** @brief Records the three bodies on fresh seeded buffers of @p rt. */
                BodyWorkload(Runtime& rt, bool replay)
                    : left_(seeded(rt)), right_(seeded(rt)), out_(seeded(rt)), graph_(rt.graph())
                {
                    NodeOptions promises;
                    promises.orders_after_dependencies = true;
                    promises.submits_fixed_work = true;
                    const Word* l = left_.data();
                    const Word* r = right_.data();
                    graph_.add_task(Reads{}, Writes(left_), folds_twice(left_.data(), 3u),
                                    promises);
                    graph_.add_task(Reads{}, Writes(right_), folds_twice(right_.data(), 5u),
                                    promises);
                    graph_.add_task(Reads(left_, right_), Writes(out_),
                                    adds_both(l, r, out_.data()), promises);
                    graph_.allow_replay(replay);
                }

                BodyWorkload(const BodyWorkload&) = delete;
                BodyWorkload& operator=(const BodyWorkload&) = delete;
                BodyWorkload(BodyWorkload&&) = delete;
                BodyWorkload& operator=(BodyWorkload&&) = delete;
                ~BodyWorkload() = default;

                /** @brief Runs @p steps steps and returns the layer the report names. */
                ExecutionLayer run(std::size_t steps) { return graph_.run(steps).value().layer; }

                /**
                 * @brief Returns the words of the last body's buffer, which every other body
                 *        reaches.
                 */
                std::vector<Word> image() const { return words_of(out_); }

            private:
                Buffer<Word> left_;  /**< Written by the first body. */
                Buffer<Word> right_; /**< Written by the second body. */
                Buffer<Word> out_;   /**< Written by the last body. */
                Graph graph_;        /**< Last, so it is destroyed before what it reads. */
        };

        /** @brief Returns the program's runtime that records replays with @p lanes. */
        Runtime& runtime_with(ReplayLanes lanes)
        {
            TestSupport::RuntimeShape shape;
            shape.replay_lanes = lanes;
            return TestSupport::RuntimeEnvironment::runtime(shape);
        }

        /** @brief Expects a wide workload replayed on @p rt to leave the bytes of the same workload on the chain. */
        void expect_wide_bytes_of_the_chain(Runtime& rt)
        {
            WideWorkload replayed(rt, true);
            WideWorkload chained(rt, false);
            for (std::size_t run = 0; run < K_RUNS; ++run)
            {
                EXPECT_EQ(replayed.run(K_STEPS), replay_layer(rt));
                EXPECT_EQ(chained.run(K_STEPS), ExecutionLayer::Chain);
                expect_same_bytes(chained.image(), replayed.image(), run);
            }
        }
    } // namespace

    /** @brief Fixture of the replay tests, which need the program's device runtime. */
    class Medium_Replay : public TestSupport::RuntimeTest
    {
    };

    /** @brief Tests that a replayed Graph leaves layer 1's bytes over many steps whose window changes at each. */
    TEST_F(Medium_Replay, AReplayedGraphLeavesTheBytesOfTheChain)
    {
        GraphWorkload replayed(runtime(), true);
        GraphWorkload chained(runtime(), false);
        for (std::size_t run = 0; run < K_RUNS; ++run)
        {
            EXPECT_EQ(replayed.run(K_STEPS), replay_layer(runtime()));
            EXPECT_EQ(chained.run(K_STEPS), ExecutionLayer::Chain);
            expect_same_bytes(chained.image(), replayed.image(), run);
        }
    }

    /** @brief Tests that a replayed DynamicGraph leaves layer 1's bytes over many steps whose window changes at each. */
    TEST_F(Medium_Replay, AReplayedDynamicGraphLeavesTheBytesOfTheChain)
    {
        DynamicWorkload replayed(runtime(), true);
        DynamicWorkload chained(runtime(), false);
        for (std::size_t run = 0; run < K_RUNS; ++run)
        {
            EXPECT_EQ(replayed.run(K_STEPS), replay_layer(runtime()));
            EXPECT_EQ(chained.run(K_STEPS), ExecutionLayer::Chain);
            expect_same_bytes(chained.image(), replayed.image(), run);
        }
    }

    /**
     * @brief Tests that a replay whose window changes at every step of a long run leaves layer 1's
     *        bytes.
     */
    TEST_F(Medium_Replay, ALongReplayOfChangingWindowsLeavesTheBytesOfTheChain)
    {
        GraphWorkload replayed(runtime(), true);
        GraphWorkload chained(runtime(), false);

        EXPECT_EQ(replayed.run(K_LONG_RUN), replay_layer(runtime()));
        EXPECT_EQ(chained.run(K_LONG_RUN), ExecutionLayer::Chain);

        expect_same_bytes(chained.image(), replayed.image(), 0);
    }

    /** @brief Tests that a task body recorded into a replay finds its device by its queue. */
    TEST_F(Medium_Replay, ARecordedBodyFindsTheDeviceOfItsQueue)
    {
        Buffer<Word> words = seeded(runtime());
        std::vector<std::optional<DeviceIndex>> found;
        NodeOptions promises;
        promises.orders_after_dependencies = true;
        promises.submits_fixed_work = true;
        Graph graph = runtime().graph();
        graph.add_task(
            Reads{}, Writes(words),
            [&found, controls = runtime().advanced(), fold = folds_twice(words.data(), 3u)](
                sycl::queue& queue, const std::vector<sycl::event>& after)
            {
                found.push_back(controls.device_of(queue));
                return fold(queue, after);
            },
            promises);
        graph.allow_replay(true);

        ASSERT_EQ(graph.run(K_STEPS).value().layer, replay_layer(runtime()));

        ASSERT_FALSE(found.empty());
        EXPECT_EQ(std::count(found.begin(), found.end(), DeviceIndex{0}),
                  static_cast<std::ptrdiff_t>(found.size()));
    }

    /**
     * @brief Tests that a replay whose window does not fit its capacity fails the run as an invalid
     *        graph.
     */
    TEST_F(Medium_Replay, AReplayedWindowPastItsCapacityIsAnInvalidGraph)
    {
        Buffer<Word> out = seeded(runtime());
        Word* o = out.data();
        auto g = runtime().graph();
        g.add_dynamic(sized([] { return K_N + 1; }), K_N, Reads{}, Writes(out),
                      [o](std::size_t i) { o[i] = 0u; });
        g.allow_replay(true);

        const auto report = g.run(2);

        ASSERT_FALSE(report.has_value());
        EXPECT_EQ(report.error().code, ErrorCode::InvalidGraph);
    }

    /** @brief Tests that a graph replays its next run after one whose window did not fit. */
    TEST_F(Medium_Replay, AGraphReplaysOnceItsWindowFitsAgain)
    {
        Buffer<Word> out = seeded(runtime());
        Word* o = out.data();
        std::size_t count = K_N + 1;
        auto g = runtime().graph();
        g.add_dynamic(sized([&count] { return count; }), K_N, Reads{}, Writes(out),
                      [o](std::size_t i) { o[i] = 0u; });
        g.allow_replay(true);
        ASSERT_FALSE(g.run(2).has_value());

        count = K_N;

        EXPECT_EQ(g.run(2).value().layer, replay_layer(runtime()));
        EXPECT_EQ(words_of(out), std::vector<Word>(K_N, 0u));
    }

    /** @brief Tests that a graph that never called allow_replay() runs on the chain. */
    TEST_F(Medium_Replay, AGraphNotAllowedToReplayRunsOnTheChain)
    {
        Buffer<Word> acc = seeded(runtime());
        auto g = runtime().graph();
        record_fixed(g, acc);
        EXPECT_EQ(g.run(K_STEPS).value().layer, ExecutionLayer::Chain);
    }

    /** @brief Tests that raw command groups bound by handle replay, and leave the bytes of the chain. */
    TEST_F(Medium_Replay, RawGroupsBoundByHandleLeaveTheBytesOfTheChain)
    {
        BoundWorkload chained(runtime(), false);
        BoundWorkload replayed(runtime(), true);

        for (std::size_t run = 0; run < K_RUNS; ++run)
        {
            EXPECT_EQ(chained.run(K_STEPS), ExecutionLayer::Chain);
            EXPECT_EQ(replayed.run(K_STEPS), replay_layer(runtime()));
            expect_same_bytes(chained.image(), replayed.image(), run);
        }
    }

    /** @brief Tests that a recomposition drops the recorded step and the next run records the new plan once. */
    TEST_F(Medium_Replay, ARecompositionRecordsTheNewPlanOnce)
    {
        if (replay_layer(runtime()) != ExecutionLayer::Replay)
            GTEST_SKIP() << "the runtime's backend does not replay";

        Buffer<Word> marks = runtime().buffer<Word>(K_N).value();
        Buffer<Word> acc = seeded(runtime());
        for (std::size_t i = 0; i < K_N; ++i)
            marks[i] = 0u;
        Word* p = marks.data();
        std::size_t calls = 0;

        auto world = runtime().dynamic_graph();
        world.region(K_KEY_COUNTED).add(Reads{}, Writes(marks), [&calls, p](sycl::handler& h)
        {
            ++calls;
            h.parallel_for(sycl::range<1>(K_N), [p](sycl::id<1> i) { p[i[0]] += 1u; });
        });
        world.allow_chain(true).allow_replay(true);

        // A composition records its step once, and its launch of several steps once.
        const std::size_t one_node_launch = K_LAUNCH_NODES;
        EXPECT_EQ(world.run(K_STEPS).value().layer, ExecutionLayer::Replay);
        EXPECT_EQ(world.run(K_STEPS).value().layer, ExecutionLayer::Replay);
        EXPECT_EQ(calls, 1u + one_node_launch) << "two runs of one composition record it once";
        const std::size_t composed = world.compose_count();

        record_fixed(world.region(K_KEY_LATE), acc);
        EXPECT_EQ(world.run(K_STEPS).value().layer, ExecutionLayer::Replay);
        EXPECT_EQ(world.compose_count(), composed + 1);
        EXPECT_EQ(calls, 2u + one_node_launch + one_node_launch / 2)
            << "the new composition records once";
        for (std::size_t i = 0; i < K_N; ++i)
            ASSERT_EQ(marks[i], static_cast<Word>(3 * K_STEPS)) << "at i=" << i;
    }

    /** @brief Tests that a recording that throws keeps the plan on the chain for its lifetime and logs once. */
    TEST_F(Medium_Replay, AFailedRecordingFallsBackToTheChainAndLogsOnce)
    {
        if (replay_layer(runtime()) != ExecutionLayer::Replay)
            GTEST_SKIP() << "the runtime's backend does not replay, so nothing is recorded";

        Buffer<Word> marks = runtime().buffer<Word>(K_N).value();
        for (std::size_t i = 0; i < K_N; ++i)
            marks[i] = 0u;
        Word* p = marks.data();
        std::size_t calls = 0;

        auto g = runtime().graph();
        // The first call of this command group is the recording's, and it throws.
        g.add(Reads{}, Writes(marks), [&calls, p](sycl::handler& h)
        {
            if (calls++ == 0)
                throw std::runtime_error("forced recording failure");
            h.parallel_for(sycl::range<1>(K_N), [p](sycl::id<1> i) { p[i[0]] += 1u; });
        });
        g.allow_replay(true);

        const TestRunner::LogCapture capture;
        for (std::size_t run = 0; run < K_RUNS; ++run)
            EXPECT_EQ(g.run(K_STEPS).value().layer, ExecutionLayer::Chain);

        EXPECT_EQ(count_messages(capture, "as a command graph failed"), 1u);
        for (std::size_t i = 0; i < K_N; ++i)
            ASSERT_EQ(marks[i], static_cast<Word>(K_RUNS * K_STEPS)) << "at i=" << i;
    }

    /** @brief Tests that a timed run of a graph that replays runs on the chain, and the next untimed run replays. */
    TEST_F(Medium_Replay, ATimedRunReportsTheChain)
    {
        GraphWorkload replayed(runtime(), true);
        GraphWorkload chained(runtime(), false);
        EXPECT_EQ(replayed.run(K_STEPS), replay_layer(runtime()));
        EXPECT_EQ(chained.run(K_STEPS), ExecutionLayer::Chain);
        {
            const Testing::RunRecorder observed(runtime());
            EXPECT_EQ(replayed.run(K_STEPS), ExecutionLayer::Chain);
            ASSERT_GE(observed.count(), 1u);
            EXPECT_EQ(observed.last().layer, ExecutionLayer::Chain);
            EXPECT_EQ(chained.run(K_STEPS), ExecutionLayer::Chain);
        }
        EXPECT_EQ(replayed.run(K_STEPS), replay_layer(runtime()));
        EXPECT_EQ(chained.run(K_STEPS), ExecutionLayer::Chain);
        expect_same_bytes(chained.image(), replayed.image(), 2);
    }

    /** @brief Tests that RuntimeConfig::force_chain keeps a graph that allows a replay on the chain. */
    TEST_F(Medium_Replay, TheForceChainFlagOfTheConfigKeepsAReplayOnTheChain)
    {
        TestSupport::RuntimeShape shape;
        shape.force_chain = true;
        Runtime& forced = TestSupport::RuntimeEnvironment::runtime(shape);
        GraphWorkload replayed(forced, true);
        EXPECT_EQ(replayed.run(K_STEPS), ExecutionLayer::Chain);
    }

    /** @brief Tests that a State rule keeps a plan that allows a replay on the chain, with the reason logged. */
    TEST_F(Medium_Replay, AStateRuleIsRefusedWithItsReason)
    {
        State<Word> field = runtime().state<Word>(K_N).value();
        for (std::size_t i = 0; i < K_N; ++i)
        {
            field[i] = static_cast<Word>(i);
            field.next()[i] = 0u;
        }
        auto g = runtime().graph();
        g.add_rule(field, [](std::size_t i, const Word* current, Word* next) { next[i] = current[i] + 1u; });
        g.allow_replay(true);

        const TestRunner::LogCapture capture(K_SUSHIRUNTIME_LOG_PROJECT, SushiLog::LogLevel::Debug);
        EXPECT_EQ(g.run(K_STEPS).value().layer, ExecutionLayer::Chain);
        EXPECT_EQ(count_messages(capture, "not replayed: a node reads host state"), 1u);
        EXPECT_EQ(field[0], static_cast<Word>(K_STEPS));
    }

    /** @brief Tests that a task body keeps a plan that allows a replay on the chain, with the reason logged. */
    TEST_F(Medium_Replay, ATaskBodyIsRefusedWithItsReason)
    {
        Buffer<Word> marks = runtime().buffer<Word>(K_N).value();
        for (std::size_t i = 0; i < K_N; ++i)
            marks[i] = 0u;
        Word* p = marks.data();

        auto g = runtime().graph();
        g.add_task(Reads{}, Writes(marks), [p](sycl::queue& queue, const std::vector<sycl::event>& after)
        {
            return queue.submit([&after, p](sycl::handler& h)
            {
                h.depends_on(after);
                h.parallel_for(sycl::range<1>(K_N), [p](sycl::id<1> i) { p[i[0]] += 1u; });
            });
        });
        g.allow_replay(true);

        const TestRunner::LogCapture capture(K_SUSHIRUNTIME_LOG_PROJECT, SushiLog::LogLevel::Debug);
        EXPECT_EQ(g.run(K_STEPS).value().layer, ExecutionLayer::Chain);
        EXPECT_EQ(count_messages(capture, "not replayed: a node is a task body"), 1u);
        EXPECT_EQ(marks[0], static_cast<Word>(K_STEPS));
    }

    /** @brief Tests that a one-kernel graph replayed a launch at a time keeps the chain's bytes. */
    TEST_F(Medium_Replay, AReplayOfALaunchAndThreeStepsLeavesTheBytesOfTheChain)
    {
        FixedWorkload replayed(runtime(), true);
        FixedWorkload chained(runtime(), false);
        for (std::size_t run = 0; run < K_RUNS; ++run)
        {
            EXPECT_EQ(replayed.run(K_LAUNCH_AND_THREE), replay_layer(runtime()));
            EXPECT_EQ(chained.run(K_LAUNCH_AND_THREE), ExecutionLayer::Chain);
            expect_same_bytes(chained.image(), replayed.image(), run);
        }
    }

    /** @brief Tests that a run of a launch and three steps records the launch once. */
    TEST_F(Medium_Replay, ARunOfALaunchAndThreeStepsRecordsTheLaunchOnce)
    {
        if (replay_layer(runtime()) != ExecutionLayer::Replay)
            GTEST_SKIP() << "the runtime's backend does not replay";

        Buffer<Word> marks = zeroed(runtime());
        Word* p = marks.data();
        std::size_t calls = 0;
        auto g = runtime().graph();
        g.add(Reads{}, Writes(marks), [&calls, p](sycl::handler& h)
        {
            ++calls;
            h.parallel_for(sycl::range<1>(K_N), [p](sycl::id<1> i) { p[i[0]] += 1u; });
        });
        g.allow_replay(true);

        EXPECT_EQ(g.run(K_LAUNCH_AND_THREE).value().layer, ExecutionLayer::Replay);
        EXPECT_EQ(g.run(K_LAUNCH_AND_THREE).value().layer, ExecutionLayer::Replay);

        EXPECT_EQ(calls, 1u + K_LAUNCH_NODES)
            << "the step and the launch are each recorded once";
        for (std::size_t i = 0; i < K_N; ++i)
            ASSERT_EQ(marks[i], static_cast<Word>(2 * K_LAUNCH_AND_THREE)) << "at i=" << i;
    }

    /** @brief Tests that a launch whose recording throws runs one step a launch and logs once. */
    TEST_F(Medium_Replay, AFailedLaunchRecordingReplaysOneStepALaunchAndLogsOnce)
    {
        if (replay_layer(runtime()) != ExecutionLayer::Replay)
            GTEST_SKIP() << "the runtime's backend does not replay, so nothing is recorded";

        Buffer<Word> marks = zeroed(runtime());
        Word* p = marks.data();
        std::size_t calls = 0;
        auto g = runtime().graph();
        // The first call records the step; the second is the launch's first copy, and it throws.
        g.add(Reads{}, Writes(marks), [&calls, p](sycl::handler& h)
        {
            if (calls++ == 1)
                throw std::runtime_error("forced launch recording failure");
            h.parallel_for(sycl::range<1>(K_N), [p](sycl::id<1> i) { p[i[0]] += 1u; });
        });
        g.allow_replay(true);

        const TestRunner::LogCapture capture;
        for (std::size_t run = 0; run < K_RUNS; ++run)
            EXPECT_EQ(g.run(K_LAUNCH_AND_THREE).value().layer, ExecutionLayer::Replay);

        EXPECT_EQ(count_messages(capture, "as one command graph failed"), 1u);
        EXPECT_EQ(calls, 2u) << "a failed launch is not recorded again";
        for (std::size_t i = 0; i < K_N; ++i)
            ASSERT_EQ(marks[i], static_cast<Word>(K_RUNS * K_LAUNCH_AND_THREE)) << "at i=" << i;
    }

    /** @brief Tests that a hook writing what a replayed kernel reads keeps the chain's bytes. */
    TEST_F(Medium_Replay, AReplayedGraphWithAHookLeavesTheBytesOfTheChain)
    {
        Buffer<Word> replayed_word = zeroed(runtime());
        Buffer<Word> chained_word = zeroed(runtime());
        Buffer<Word> replayed_out = seeded(runtime());
        Buffer<Word> chained_out = seeded(runtime());
        FixedWorkload replayed(runtime(), true);
        FixedWorkload chained(runtime(), false);
        replayed.add_hooked_kernel(replayed_word, replayed_out);
        chained.add_hooked_kernel(chained_word, chained_out);

        for (std::size_t run = 0; run < K_RUNS; ++run)
        {
            EXPECT_EQ(replayed.run(K_LAUNCH_AND_THREE), replay_layer(runtime()));
            EXPECT_EQ(chained.run(K_LAUNCH_AND_THREE), ExecutionLayer::Chain);
            expect_same_bytes(words_of(chained_out), words_of(replayed_out), run);
            expect_same_bytes(chained.image(), replayed.image(), run);
        }
    }

    /** @brief Tests that a wide graph replayed on the lanes its costs choose leaves the bytes of the chain. */
    TEST_F(Medium_Replay, AWideGraphOnCostedLanesLeavesTheBytesOfTheChain)
    {
        expect_wide_bytes_of_the_chain(runtime_with(ReplayLanes::Costed));
    }

    /** @brief Tests that a wide graph replayed on one lane leaves the bytes of the chain. */
    TEST_F(Medium_Replay, AWideGraphOnOneLaneLeavesTheBytesOfTheChain)
    {
        expect_wide_bytes_of_the_chain(runtime_with(ReplayLanes::Single));
    }

    /** @brief Tests that a wide graph replayed with every dependency as an edge leaves the bytes of the chain. */
    TEST_F(Medium_Replay, AWideGraphWithEveryEdgeLeavesTheBytesOfTheChain)
    {
        expect_wide_bytes_of_the_chain(runtime_with(ReplayLanes::EveryEdge));
    }

    /**
     * @brief Tests that bodies which promise fixed work replay every kernel they submit, in the
     *        chain's bytes.
     */
    TEST_F(Medium_Replay, BodiesThatSubmitFixedWorkLeaveTheBytesOfTheChain)
    {
        BodyWorkload replayed(runtime(), true);
        BodyWorkload chained(runtime(), false);
        for (std::size_t run = 0; run < K_RUNS; ++run)
        {
            EXPECT_EQ(replayed.run(K_STEPS), replay_layer(runtime()));
            EXPECT_EQ(chained.run(K_STEPS), ExecutionLayer::Chain);
            expect_same_bytes(chained.image(), replayed.image(), run);
        }
    }

    /**
     * @brief Tests that a wide graph laid out on two lanes reports them and leaves the bytes of the
     *        chain.
     */
    TEST_F(Medium_Replay, AWideGraphOnTheLanesAskedForLeavesTheBytesOfTheChain)
    {
        TestSupport::RuntimeShape shape;
        shape.replay_lane_count = 2;
        Runtime& rt = TestSupport::RuntimeEnvironment::runtime(shape);
        if (replay_layer(rt) != ExecutionLayer::Replay)
            GTEST_SKIP() << "the runtime's backend does not replay";
        WideWorkload replayed(rt, true);
        WideWorkload chained(rt, false);

        const ReplayStatistics recorded = replayed.report(K_STEPS).replay;
        static_cast<void>(chained.run(K_STEPS));

        EXPECT_EQ(recorded.layout, RecordedLayout::FixedLanes);
        EXPECT_EQ(recorded.lanes, 2u);
        expect_same_bytes(chained.image(), replayed.image(), 0);
    }

    /** @brief Tests that a graph with every edge reports the plan's edges and no idle kernel. */
    TEST_F(Medium_Replay, AVerbatimRecordingReportsThePlansEdges)
    {
        Runtime& rt = runtime_with(ReplayLanes::EveryEdge);
        if (replay_layer(rt) != ExecutionLayer::Replay)
            GTEST_SKIP() << "the runtime's backend does not replay";

        const ReplayStatistics recorded = WideWorkload(rt, true).report(1).replay;

        EXPECT_EQ(recorded.layout, RecordedLayout::EveryEdge);
        EXPECT_EQ(recorded.edges, K_BRANCHES * (K_BRANCH_NODES - 1) + K_BRANCHES);
        EXPECT_EQ(recorded.idle_kernels, 0u);
        EXPECT_EQ(recorded.steps_per_launch, 1u);
    }

    /** @brief Tests that a run of several launches reports the steps one launch runs. */
    TEST_F(Medium_Replay, ARunOfLaunchesReportsTheStepsOfOne)
    {
        if (replay_layer(runtime()) != ExecutionLayer::Replay)
            GTEST_SKIP() << "the runtime's backend does not replay";
        Buffer<Word> acc = seeded(runtime());
        auto g = runtime().graph();
        record_fixed(g, acc);
        g.allow_replay(true);

        EXPECT_EQ(g.run(K_LAUNCH_AND_THREE).value().replay.steps_per_launch, K_LAUNCH_NODES);
    }

    /** @brief Tests that a runtime whose launches record one node runs one step a launch. */
    TEST_F(Medium_Replay, ALaunchOfOneNodeRunsOneStep)
    {
        TestSupport::RuntimeShape shape;
        shape.replay_launch_nodes = 1;
        Runtime& rt = TestSupport::RuntimeEnvironment::runtime(shape);
        if (replay_layer(rt) != ExecutionLayer::Replay)
            GTEST_SKIP() << "the runtime's backend does not replay";
        Buffer<Word> acc = seeded(rt);
        auto g = rt.graph();
        record_fixed(g, acc);
        g.allow_replay(true);

        EXPECT_EQ(g.run(K_LAUNCH_AND_THREE).value().replay.steps_per_launch, 1u);
    }

    /**
     * @brief Tests that a wide graph that is not raced reports the prediction and no measured time.
     */
    TEST_F(Medium_Replay, AWideGraphThatIsNotRacedReportsOnlyThePrediction)
    {
        TestSupport::RuntimeShape shape;
        shape.replay_race = false;
        Runtime& rt = TestSupport::RuntimeEnvironment::runtime(shape);
        if (replay_layer(rt) != ExecutionLayer::Replay)
            GTEST_SKIP() << "the runtime's backend does not replay";
        WideWorkload replayed(rt, true);

        const ReplayStatistics recorded = replayed.report(K_RACE_STEPS).replay;

        EXPECT_GT(recorded.predicted_step_us, 0.0);
        EXPECT_DOUBLE_EQ(recorded.measured_step_us, 0.0);
    }

    /**
     * @brief Tests that a wide graph run past its race reports the step time the winner was
     *        measured at.
     */
    TEST_F(Medium_Replay, AWideGraphPastItsRaceReportsTheMeasuredTime)
    {
        Runtime& rt = runtime_with(ReplayLanes::Costed);
        if (replay_layer(rt) != ExecutionLayer::Replay)
            GTEST_SKIP() << "the runtime's backend does not replay";
        WideWorkload replayed(rt, true);

        EXPECT_GT(replayed.report(K_RACE_STEPS).replay.measured_step_us, 0.0);
    }

    /** @brief Tests that a run on the chain reports no recording. */
    TEST_F(Medium_Replay, AChainedRunReportsNoRecording)
    {
        EXPECT_EQ(WideWorkload(runtime(), false).report(1).replay.layout, RecordedLayout::None);
    }

    /** @brief Tests that a reused plan whose kernels capture new values replays the new work, as the chain runs it. */
    TEST_F(Medium_Replay, AReusedPlanWithChangedCapturesReplaysTheNewWork)
    {
        RerecordedWorkload replayed(runtime(), true);
        RerecordedWorkload chained(runtime(), false);
        for (std::size_t run = 0; run < K_RUNS; ++run)
        {
            EXPECT_EQ(replayed.run(run), replay_layer(runtime()));
            EXPECT_EQ(chained.run(run), ExecutionLayer::Chain);
            expect_same_bytes(chained.image(), replayed.image(), run);
        }
    }

    /** @brief Tests that a reused plan whose kernels capture the same values replays the bytes of the chain. */
    TEST_F(Medium_Replay, AReusedPlanWithEqualCapturesLeavesTheBytesOfTheChain)
    {
        RerecordedWorkload replayed(runtime(), true);
        RerecordedWorkload chained(runtime(), false);
        for (std::size_t run = 0; run < K_RUNS; ++run)
        {
            EXPECT_EQ(replayed.run(0), replay_layer(runtime()));
            EXPECT_EQ(chained.run(0), ExecutionLayer::Chain);
            expect_same_bytes(chained.image(), replayed.image(), run);
        }
    }
} // namespace ReplayTests
