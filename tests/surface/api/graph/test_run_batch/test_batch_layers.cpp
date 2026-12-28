/**************************************************************************/
/* test_batch_layers.cpp                                                  */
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
 * @file test_batch_layers.cpp
 * @brief Tests the layers a RunBatch runs on and that each leaves the bytes of run().
 * @see tests/surface/api/graph/README.md
 * @author Mustafa Garip
 */

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/device_index.hpp>
#include <SushiRuntime/api/data/state.hpp>
#include <SushiRuntime/api/graph/access.hpp>
#include <SushiRuntime/api/graph/batch_run_handle.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/graph/recorder.hpp>
#include <SushiRuntime/api/graph/run_batch.hpp>
#include <SushiRuntime/api/runtime/advanced_controls.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>
#include <SushiRuntime/api/vocabulary/dynamic.hpp>
#include <SushiRuntime/api/vocabulary/late_count.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/execution/chain_replay.hpp>
#include <SushiRuntime/report/run_report.hpp>

#include "support/eventually.hpp"
#include "support/runtime_environment.hpp"

using namespace SushiRuntime;

#if !defined(SYCL_IMPLEMENTATION_ACPP)

/**
 * @brief Tests which layers the steps of a RunBatch run on, and that each leaves the bytes of
 *        run().
 */
namespace BatchLayerTests
{
    namespace
    {
        /** @brief Names the element type of every buffer here; unsigned, so overflow wraps. */
        using Word = std::uint32_t;

        constexpr std::size_t K_N = 256;

        /**
         * @brief Counts the steps of the batch's first entry: one launch of a one-node plan and
         *        four more.
         */
        constexpr std::size_t K_FIRST_STEPS = 20;

        /** @brief Counts the steps of the batch's second entry. */
        constexpr std::size_t K_SECOND_STEPS = 3;

        /** @brief Counts the steps of the batch's third entry, which runs the first graph again. */
        constexpr std::size_t K_THIRD_STEPS = 2;

        /** @brief Counts the steps of the whole batch. */
        constexpr std::size_t K_BATCH_STEPS = K_FIRST_STEPS + K_SECOND_STEPS + K_THIRD_STEPS;

        /** @brief Bounds the wait for a batch that ends in about a millisecond. */
        constexpr std::chrono::seconds K_END_LIMIT{5};

        /** @brief Returns a buffer of K_N words, each its index plus @p offset. */
        Buffer<Word> seeded(Runtime& rt, std::size_t offset)
        {
            Buffer<Word> buffer = rt.buffer<Word>(K_N).value();
            for (std::size_t i = 0; i < K_N; ++i)
                buffer[i] = static_cast<Word>(i + offset);
            return buffer;
        }

        /** @brief Returns a copy of the words at @p words. */
        std::vector<Word> copied(const Word* words)
        {
            return std::vector<Word>(words, words + K_N);
        }

        /**
         * @brief Records a kernel that folds a neighbour's word of @p from into each word of @p
         *        into.
         */
        void record_fold(Graph& graph, Buffer<Word>& into, Buffer<Word>& from)
        {
            const Word* read = from.data();
            Word* written = into.data();
            graph.add(K_N, Reads(from), Writes(into),
                      [read, written](std::size_t i)
                      {
                          written[i] = written[i] * 3u + read[(i + 1) % K_N] + 1u;
                      });
        }

        /** @brief Returns whether device 0 of @p rt replays a plan that allows it. */
        bool replays(Runtime& rt)
        {
            const sycl::device device = rt.advanced().queue(DeviceIndex{0}).get_device();
            return SushiRuntime::Internal::Execution::replays_on(device);
        }

        /**
         * @brief Owns two graphs that each fold the other's buffer into their own, so a step out of
         *        its order changes the bytes.
         */
        class CoupledPair final
        {
            public:
                /** @brief Records one kernel a graph on fresh seeded buffers of @p rt. */
                CoupledPair(Runtime& rt, bool first_replays, bool second_replays)
                    : left_(seeded(rt, 0)),
                      right_(seeded(rt, K_N)),
                      first_(rt.graph()),
                      second_(rt.graph())
                {
                    record_fold(first_, left_, right_);
                    record_fold(second_, right_, left_);
                    first_.allow_replay(first_replays);
                    second_.allow_replay(second_replays);
                }

                CoupledPair(const CoupledPair&) = delete;
                CoupledPair& operator=(const CoupledPair&) = delete;
                CoupledPair(CoupledPair&&) = delete;
                CoupledPair& operator=(CoupledPair&&) = delete;
                ~CoupledPair() = default;

                /** @brief Returns the graph of the first and the third entry. */
                Graph& first()
                {
                    return first_;
                }

                /** @brief Returns the graph of the second entry. */
                Graph& second()
                {
                    return second_;
                }

                /**
                 * @brief Adds a host node that adds one to the first word the second graph writes.
                 */
                void add_host_node()
                {
                    Word* written = right_.data();
                    second_.add_host(Reads{}, Writes(right_),
                                     [written]()
                                     {
                                         written[0] += 1u;
                                     });
                }

                /** @brief Adds a hook that counts the steps of the second graph into @p calls. */
                void add_hook(std::size_t& calls)
                {
                    second_.before_each_step(
                        [&calls](std::size_t)
                        {
                            ++calls;
                        });
                }

                /** @brief Runs the batch's entries as three runs of their own, in list order. */
                void run_alone()
                {
                    static_cast<void>(first_.run(K_FIRST_STEPS).value());
                    static_cast<void>(second_.run(K_SECOND_STEPS).value());
                    static_cast<void>(first_.run(K_THIRD_STEPS).value());
                }

                /** @brief Starts the three entries as one batch. */
                BatchRunHandle start_batch()
                {
                    return RunBatch()
                        .add(first_, K_FIRST_STEPS)
                        .add(second_, K_SECOND_STEPS)
                        .add(first_, K_THIRD_STEPS)
                        .run_async()
                        .value();
                }

                /** @brief Runs the three entries as one batch and returns its report. */
                RunReport run_batch()
                {
                    BatchRunHandle handle = start_batch();
                    return handle.wait().value();
                }

                /** @brief Returns the words of both buffers, those of the first graph's first. */
                std::vector<Word> image() const
                {
                    std::vector<Word> words = copied(left_.data());
                    const std::vector<Word> right = copied(right_.data());
                    words.insert(words.end(), right.begin(), right.end());
                    return words;
                }

            private:
                Buffer<Word> left_;  /**< Written by the first graph, read by the second. */
                Buffer<Word> right_; /**< Written by the second graph, read by the first. */
                Graph first_;        /**< After the buffers, so it is destroyed before them. */
                Graph second_;       /**< After the buffers, so it is destroyed before them. */
        };

        /**
         * @brief Names which graphs of the pair allow a replay, and the steps a replay then runs.
         */
        struct ReplayRow
        {
                const char* name;     /**< The row's name. */
                bool first_replays;   /**< Whether the first graph allows a replay. */
                bool second_replays;  /**< Whether the second graph allows one. */
                std::size_t replayed; /**< The steps replayed where the device replays. */
        };

        /** @brief Runs the pair of each row, on the program's runtime. */
        class Medium_BatchLayerRows : public TestSupport::RuntimeTest,
                                      public ::testing::WithParamInterface<ReplayRow>
        {
            protected:
                /** @brief Returns the row's pair on fresh buffers. */
                CoupledPair pair()
                {
                    return CoupledPair(runtime(), GetParam().first_replays,
                                       GetParam().second_replays);
                }

                /** @brief Returns the steps of the row's batch that device 0 replays. */
                std::size_t replayed_steps()
                {
                    return replays(runtime()) ? GetParam().replayed : 0;
                }
        };

        /** @brief Runs the batches that are no row, on the program's runtime. */
        class Medium_BatchLayers : public TestSupport::RuntimeTest
        {
        };

        /** @brief Records a kernel over K_N words of @p out whose live count @p count gives. */
        void record_counted(Graph& graph, Buffer<Word>& out, Dynamic::CountProvider count)
        {
            Word* written = out.data();
            Dynamic window;
            window.sized(std::move(count));
            graph.add_dynamic(std::move(window), K_N, Reads{}, Writes(out),
                              [written](std::size_t i)
                              {
                                  written[i] = 1000u;
                              });
        }

        /**
         * @brief Records a resolver that adds one to the word of @p seen its live @p count names.
         */
        void record_seen_count(Graph& graph, Buffer<Word>& seen, const LateCount& count)
        {
            Word* words = seen.data();
            graph.recorder().resolve(std::array<LateCount, 1>{count}, seen.device_index().value(),
                                     Access(Reads(), Writes(seen)),
                                     [words](const std::array<std::size_t, 1>& live)
                                     {
                                         words[live[0]] += 1u;
                                     });
        }
    } // namespace

    /**
     * @brief Tests that a batch leaves the bytes its entries leave when each is a run of its own.
     */
    TEST_P(Medium_BatchLayerRows, ABatchLeavesTheBytesOfItsEntriesOwnRuns)
    {
        CoupledPair alone = pair();
        CoupledPair batched = pair();

        alone.run_alone();
        static_cast<void>(batched.run_batch());

        EXPECT_EQ(batched.image(), alone.image());
    }

    /** @brief Tests that a second batch of the same graphs continues from the first one's bytes. */
    TEST_P(Medium_BatchLayerRows, ASecondBatchContinuesFromTheFirst)
    {
        CoupledPair alone = pair();
        CoupledPair batched = pair();

        alone.run_alone();
        alone.run_alone();
        static_cast<void>(batched.run_batch());
        static_cast<void>(batched.run_batch());

        EXPECT_EQ(batched.image(), alone.image());
    }

    /**
     * @brief Tests that the report counts the steps of each layer, and names the replay only for a
     *        batch of replays.
     */
    TEST_P(Medium_BatchLayerRows, TheReportNamesTheStepsOfEachLayer)
    {
        CoupledPair batched = pair();
        const std::size_t replayed = replayed_steps();

        const RunReport report = batched.run_batch();

        EXPECT_EQ(report.layer,
                  replayed == K_BATCH_STEPS ? ExecutionLayer::Replay : ExecutionLayer::Chain);
        EXPECT_EQ(report.layer_steps.replay, replayed);
        EXPECT_EQ(report.layer_steps.chain, K_BATCH_STEPS - replayed);
        EXPECT_EQ(report.layer_steps.scheduler, 0u);
        EXPECT_EQ(report.layer_steps.host, 0u);
    }

    INSTANTIATE_TEST_SUITE_P(
        , Medium_BatchLayerRows,
        ::testing::Values(ReplayRow{"BothChained", false, false, 0},
                          ReplayRow{"BothReplayed", true, true, K_BATCH_STEPS},
                          ReplayRow{"TheFirstReplayed", true, false, K_FIRST_STEPS + K_THIRD_STEPS},
                          ReplayRow{"TheSecondReplayed", false, true, K_SECOND_STEPS}),
        [](const ::testing::TestParamInfo<ReplayRow>& row)
        {
            return std::string(row.param.name);
        });

    /** @brief Tests that one graph with native host work keeps the whole batch on the scheduler. */
    TEST_F(Medium_BatchLayers, ABatchWithAHostNodeRunsOnTheScheduler)
    {
        CoupledPair alone(runtime(), true, true);
        CoupledPair batched(runtime(), true, true);
        alone.add_host_node();
        batched.add_host_node();

        alone.run_alone();
        const RunReport report = batched.run_batch();

        EXPECT_EQ(report.layer, ExecutionLayer::Scheduler);
        EXPECT_EQ(report.layer_steps.scheduler, K_BATCH_STEPS);
        EXPECT_EQ(batched.image(), alone.image());
    }

    /**
     * @brief Tests that a hook, which the host calls between two steps, keeps the batch on the
     *        scheduler.
     */
    TEST_F(Medium_BatchLayers, ABatchWithAHookRunsOnTheScheduler)
    {
        std::size_t calls = 0;
        CoupledPair alone(runtime(), true, true);
        CoupledPair batched(runtime(), true, true);
        batched.add_hook(calls);

        alone.run_alone();
        const RunReport report = batched.run_batch();

        EXPECT_EQ(report.layer, ExecutionLayer::Scheduler);
        EXPECT_EQ(calls, K_SECOND_STEPS);
        EXPECT_EQ(batched.image(), alone.image());
    }

    /**
     * @brief Tests that the handle of an in-order batch becomes ready though nothing waits for it.
     */
    TEST_F(Medium_BatchLayers, AnInOrderBatchBecomesReadyWithoutAWait)
    {
        CoupledPair batched(runtime(), true, false);

        BatchRunHandle handle = batched.start_batch();

        EXPECT_TRUE(TestSupport::eventually(
            [&handle]()
            {
                return handle.ready();
            },
            K_END_LIMIT));
        EXPECT_TRUE(handle.pending()) << "ready() must not end the batch";
        EXPECT_TRUE(handle.wait().has_value());
    }

    /**
     * @brief Tests that a second batch is refused until the first, submitted in order, was waited
     *        for.
     */
    TEST_F(Medium_BatchLayers, ASecondBatchWhileAnInOrderBatchIsPendingIsRefused)
    {
        CoupledPair pending(runtime(), true, false);
        CoupledPair refused(runtime(), true, false);
        BatchRunHandle handle = pending.start_batch();

        const auto second = RunBatch().add(refused.first()).run_async();

        ASSERT_FALSE(second.has_value());
        EXPECT_EQ(second.error().code, ErrorCode::InvalidState);
        EXPECT_TRUE(handle.wait().has_value());
        EXPECT_TRUE(refused.run_batch().is_successful)
            << "the runtime is free once the batch ended";
    }

    /**
     * @brief Tests that two entries of one graph advance its State once a step, as one run does.
     */
    TEST_F(Medium_BatchLayers, AStateAdvancesOnceAStepAcrossTheEntriesOfAnInOrderBatch)
    {
        State<Word> field = runtime().state<Word>(K_N).value();
        for (std::size_t i = 0; i < K_N; ++i)
            field.current()[i] = 1u;
        Graph graph = runtime().graph();
        graph.add_rule(field,
                       [](std::size_t i, const Word* current, Word* next)
                       {
                           next[i] = current[i] * 3u;
                       });

        BatchRunHandle handle = RunBatch().add(graph, 2).add(graph, 3).run_async().value();
        const RunReport report = handle.wait().value();

        EXPECT_EQ(report.layer_steps.chain, 5u);
        EXPECT_EQ(copied(field.current()), std::vector<Word>(K_N, 243u)) << "three to the fifth";
    }

    /** @brief Tests that each entry of one graph resolves the count it was given. */
    TEST_F(Medium_BatchLayers, EachEntryOfAnInOrderBatchResolvesItsOwnCount)
    {
        Buffer<Word> seen = runtime().buffer<Word>(4).value();
        for (std::size_t i = 0; i < 4; ++i)
            seen[i] = 0u;
        const LateCount count = LateCount::from_host(3,
                                                     []()
                                                     {
                                                         return std::size_t{0};
                                                     });
        Graph graph = runtime().graph();
        record_seen_count(graph, seen, count);

        BatchRunHandle handle = RunBatch()
                                    .add(graph, 1, {{count, 1}})
                                    .add(graph, 2, {{count, 3}})
                                    .run_async()
                                    .value();
        const RunReport report = handle.wait().value();

        EXPECT_EQ(report.layer_steps.chain, 3u);
        EXPECT_EQ((std::vector<Word>{seen[0], seen[1], seen[2], seen[3]}),
                  (std::vector<Word>{0u, 1u, 0u, 2u}));
    }

    /** @brief Tests that a provider sees what the entry before wrote, on the scheduler. */
    TEST_F(Medium_BatchLayers, RegressionAProviderSeesWhatTheEntryBeforeWrote)
    {
        Buffer<Word> live = seeded(runtime(), 0);
        Buffer<Word> out = seeded(runtime(), 0);
        Word* counted = live.data();
        Graph first = runtime().graph();
        Graph second = runtime().graph();
        first.add(K_N, Reads{}, Writes(live),
                  [counted](std::size_t i)
                  {
                      counted[i] = 3u;
                  });
        record_counted(second, out,
                       [counted]()
                       {
                           return static_cast<std::size_t>(counted[0]);
                       });

        BatchRunHandle handle = RunBatch().add(first).add(second).run_async().value();
        const RunReport report = handle.wait().value();

        EXPECT_EQ(report.layer, ExecutionLayer::Scheduler);
        EXPECT_EQ(out[2], 1000u) << "the last element of the count the first graph wrote";
        EXPECT_EQ(out[3], 3u) << "the element after it keeps its seed";
    }

    /**
     * @brief Tests that a count's provider, asked after a step, keeps the batch on the scheduler.
     */
    TEST_F(Medium_BatchLayers, ACountThatAsksItsProviderAfterAStepKeepsTheBatchOnTheScheduler)
    {
        Buffer<Word> seen = seeded(runtime(), 0);
        const LateCount count = LateCount::from_host(3,
                                                     []()
                                                     {
                                                         return std::size_t{2};
                                                     });
        Graph graph = runtime().graph();
        record_seen_count(graph, seen, count);

        BatchRunHandle handle =
            RunBatch().add(graph, 1, {{count, 1}}).add(graph).run_async().value();
        const RunReport report = handle.wait().value();

        EXPECT_EQ(report.layer, ExecutionLayer::Scheduler);
        EXPECT_EQ(seen[1], 2u) << "the seed and the first entry's own count";
        EXPECT_EQ(seen[2], 3u) << "the seed and the provider's count";
    }

    /**
     * @brief Tests that an entry with counts of its own is not replayed from a recording of the
     *        graph's.
     */
    TEST_F(Medium_BatchLayers, AReplayingGraphResolvesTheCountOfItsEntry)
    {
        Buffer<Word> seen = runtime().buffer<Word>(4).value();
        for (std::size_t i = 0; i < 4; ++i)
            seen[i] = 0u;
        const LateCount count = LateCount::fixed(3);
        Graph graph = runtime().graph();
        record_seen_count(graph, seen, count);
        graph.allow_replay(true);
        const std::size_t replayed = replays(runtime()) ? 2 : 0;

        BatchRunHandle handle =
            RunBatch().add(graph, 1, {{count, 1}}).add(graph, 2).run_async().value();
        const RunReport report = handle.wait().value();

        EXPECT_EQ(report.layer_steps.replay, replayed);
        EXPECT_EQ(report.layer_steps.chain, 3u - replayed);
        EXPECT_EQ((std::vector<Word>{seen[0], seen[1], seen[2], seen[3]}),
                  (std::vector<Word>{0u, 1u, 0u, 2u}));
    }

    /**
     * @brief Tests that a provider that throws fails an in-order batch, whose later steps never
     *        start.
     */
    TEST_F(Medium_BatchLayers, AThrowingProviderFailsAnInOrderBatchAndStartsNoLaterStep)
    {
        Buffer<Word> first_out = seeded(runtime(), 0);
        Buffer<Word> second_out = seeded(runtime(), 0);
        Graph first = runtime().graph();
        Graph second = runtime().graph();
        record_counted(first, first_out,
                       []() -> std::size_t
                       {
                           throw std::runtime_error("no count for the step");
                       });
        record_fold(second, second_out, first_out);

        BatchRunHandle handle = RunBatch().add(first).add(second).run_async().value();
        const auto report = handle.wait();

        ASSERT_FALSE(report.has_value());
        EXPECT_EQ(report.error().code, ErrorCode::KernelFailed);
        EXPECT_EQ(first_out[0], 0u) << "the step without a count must not run";
        EXPECT_EQ(second_out[0], 0u) << "the second graph must not run";
    }

    /** @brief Tests that a count past its capacity fails an in-order batch as it fails a run. */
    TEST_F(Medium_BatchLayers, ACountPastItsCapacityFailsAnInOrderBatch)
    {
        Buffer<Word> out = seeded(runtime(), 0);
        Graph graph = runtime().graph();
        record_counted(graph, out,
                       []()
                       {
                           return K_N + 1;
                       });

        BatchRunHandle handle = RunBatch().add(graph).run_async().value();
        const auto report = handle.wait();

        ASSERT_FALSE(report.has_value());
        EXPECT_EQ(report.error().code, ErrorCode::InvalidGraph);
    }

    /** @brief Tests that a cancel sent once an in-order batch is submitted leaves it whole. */
    TEST_F(Medium_BatchLayers, ACancelAfterAnInOrderBatchIsSubmittedLeavesItWhole)
    {
        CoupledPair alone(runtime(), true, false);
        CoupledPair batched(runtime(), true, false);
        alone.run_alone();

        BatchRunHandle handle = batched.start_batch();
        batched.first().cancel();
        const RunReport report = handle.wait().value();

        EXPECT_FALSE(report.cancelled);
        EXPECT_EQ(batched.image(), alone.image());
    }

    /** @brief Tests that a cancel sent while the batch records its replays starts no step. */
    TEST_F(Medium_BatchLayers, RegressionACancelWhileABatchIsRecordedIsKept)
    {
        if (!replays(runtime()))
            GTEST_SKIP() << "device 0 replays no plan, so the batch records nothing.";
        Buffer<Word> out = seeded(runtime(), 0);
        Word* written = out.data();
        NodeOptions promises;
        promises.orders_after_dependencies = true;
        promises.submits_fixed_work = true;
        Graph graph = runtime().graph();
        graph.add_task(
            Reads{}, Writes(out),
            [&graph, written](sycl::queue& queue, const std::vector<sycl::event>& after)
            {
                graph.cancel();
                return queue.submit(
                    [&after, written](sycl::handler& h)
                    {
                        h.depends_on(after);
                        h.single_task(
                            [written]()
                            {
                                written[0] = 1000u;
                            });
                    });
            },
            promises);
        graph.allow_replay(true);

        BatchRunHandle handle = RunBatch().add(graph).run_async().value();
        const RunReport report = handle.wait().value();

        EXPECT_TRUE(report.cancelled);
        EXPECT_EQ(out[0], 0u) << "no step may start after the cancel";
    }

    /** @brief Tests that a handle dropped without a wait still ends its in-order batch. */
    TEST_F(Medium_BatchLayers, ADroppedHandleEndsItsInOrderBatch)
    {
        CoupledPair alone(runtime(), true, true);
        CoupledPair batched(runtime(), true, true);

        alone.run_alone();
        {
            const BatchRunHandle dropped = batched.start_batch();
        }

        EXPECT_EQ(batched.image(), alone.image());
    }
} // namespace BatchLayerTests

#endif
