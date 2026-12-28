/**************************************************************************/
/* test_run_batch.cpp                                                     */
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
 * @file test_run_batch.cpp
 * @brief Tests RunBatch: order under one wait, refusal, cancel, an async error and per-entry counts.
 * @see tests/surface/api/graph/README.md
 * @author Mustafa Garip
 */

#include <array>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/graph/access.hpp>
#include <SushiRuntime/api/graph/batch_run_handle.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/graph/recorder.hpp>
#include <SushiRuntime/api/graph/run_batch.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>
#include <SushiRuntime/api/vocabulary/late_count.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/report/run_report.hpp>
#include <SushiRuntime/sycl/sycl_compat.hpp>

#include "support/host_runtime.hpp"
#include "support/runtime_environment.hpp"

using namespace SushiRuntime;

/** @brief Fixture of the batch tests, which run on a host runtime and step its executor. */
class Small_RunBatch : public TestSupport::HostRuntimeTest
{
    protected:
        /** @brief Returns a graph of one host node that appends @p label to @p order. */
        Graph labelled(std::vector<int>& order, int label)
        {
            Graph graph = runtime().graph();
            graph.add_host([&order, label]() { order.push_back(label); });
            return graph;
        }

        /** @brief Returns a buffer of @p count zero words. */
        Buffer<std::uint32_t> zeroed_words(std::size_t count)
        {
            Buffer<std::uint32_t> words = runtime().buffer<std::uint32_t>(count).value();
            for (std::size_t i = 0; i < count; ++i)
                words[i] = 0;
            return words;
        }

        /**
         * @brief Returns a graph of one resolver that adds one to the word of @p seen its @p count
         *        names.
         */
        Graph counting(Buffer<std::uint32_t>& seen, const LateCount& count)
        {
            std::uint32_t* words = seen.data();
            Graph graph = runtime().graph();
            graph.recorder().resolve(std::array<LateCount, 1>{count}, seen.device_index().value(),
                                     Access(Reads(), Writes(seen)),
                                     [words](const std::array<std::size_t, 1>& live)
                                     {
                                         words[live[0]] += 1;
                                     });
            return graph;
        }
};

/** @brief Tests that three graphs of a batch run in list order under one wait. */
TEST_F(Small_RunBatch, ThreeGraphsRunInListOrderUnderOneWait)
{
    std::vector<int> order;
    Graph first = labelled(order, 1);
    Graph second = labelled(order, 2);
    Graph third = labelled(order, 3);

    auto handle = RunBatch().add(first).add(second, 2).add(third).run_async().value();
    const bool pending = handle.pending();
    const auto report = handle.wait();

    EXPECT_TRUE(pending);
    ASSERT_TRUE(report.has_value());
    EXPECT_EQ(order, (std::vector<int>{1, 2, 2, 3}));
}

/** @brief Tests that a second batch is refused with InvalidState while the first is pending. */
TEST_F(Small_RunBatch, ASecondBatchWhileOneIsPendingIsRefused)
{
    std::vector<int> order;
    Graph first = labelled(order, 1);
    Graph second = labelled(order, 2);
    auto pending = RunBatch().add(first).run_async().value();

    const auto refused = RunBatch().add(second).run_async();

    ASSERT_FALSE(refused.has_value());
    EXPECT_EQ(refused.error().code, ErrorCode::InvalidState);
    ASSERT_TRUE(pending.wait().has_value());
    EXPECT_EQ(order, (std::vector<int>{1}));
}

/** @brief Tests that the report counts every step of a batch of host nodes as the scheduler's. */
TEST_F(Small_RunBatch, TheReportCountsTheStepsOfTheScheduler)
{
    std::vector<int> order;
    Graph first = labelled(order, 1);
    Graph second = labelled(order, 2);

    auto handle = RunBatch().add(first, 2).add(second, 3).run_async().value();
    const RunReport report = handle.wait().value();

    EXPECT_EQ(report.layer, ExecutionLayer::Scheduler);
    EXPECT_EQ(report.layer_steps.scheduler, 5u);
}

/** @brief Tests that two pending entries of one plan with different counts each see their own count. */
TEST_F(Small_RunBatch, TwoEntriesOfOnePlanEachSeeTheirOwnCount)
{
    auto seen = zeroed_words(4);
    const LateCount count = LateCount::from_host(3, []() { return std::size_t{0}; });
    Graph graph = counting(seen, count);

    auto handle = RunBatch().add(graph, 1, {{count, 1}}).add(graph, 1, {{count, 3}}).run_async().value();
    const auto report = handle.wait();

    ASSERT_TRUE(report.has_value());
    EXPECT_EQ(seen[0], 0u);
    EXPECT_EQ(seen[1], 1u);
    EXPECT_EQ(seen[2], 0u);
    EXPECT_EQ(seen[3], 1u);
}

/**
 * @brief Tests that an entry with no count of its own asks the provider, whatever the entry before
 *        was given.
 */
TEST_F(Small_RunBatch, RegressionAnEntryWithoutCountsKeepsTheProvidersCount)
{
    auto seen = zeroed_words(4);
    const LateCount count = LateCount::from_host(3, []() { return std::size_t{2}; });
    Graph graph = counting(seen, count);

    auto handle = RunBatch().add(graph, 1, {{count, 1}}).add(graph).run_async().value();
    const auto report = handle.wait();

    ASSERT_TRUE(report.has_value());
    EXPECT_EQ(seen[1], 1u) << "the first entry's own count";
    EXPECT_EQ(seen[2], 1u) << "the provider's count";
}

/** @brief Tests that cancel() on a graph of a pending batch stops the batch: no step starts after it. */
TEST_F(Small_RunBatch, CancelOnAGraphOfAPendingBatchStartsNoLaterStep)
{
    std::vector<int> order;
    Graph first = labelled(order, 1);
    Graph second = labelled(order, 2);
    auto handle = RunBatch().add(first).add(second).run_async().value();

    first.cancel();
    const auto report = handle.wait();

    ASSERT_TRUE(report.has_value());
    EXPECT_TRUE(report->cancelled);
    EXPECT_TRUE(order.empty());
}

#if !defined(SYCL_IMPLEMENTATION_ACPP)
/** @brief Fixture of the batch tests that need a device queue, which run on the program's runtime. */
class Medium_RunBatch : public TestSupport::RuntimeTest
{
};

namespace
{
    /** @brief Records a graph whose task throws from a host_task, an error SYCL reports only asynchronously. */
    Graph record_asynchronous_failure(Runtime& rt, Buffer<int>& buf)
    {
        Graph graph = rt.graph();
        graph.add_task(Reads{}, Writes(buf),
                       [](sycl::queue& queue, const std::vector<sycl::event>& events)
        {
            return queue.submit([&events](sycl::handler& handler)
            {
                handler.depends_on(events);
                SushiRuntime::Detail::enqueue_host_task(handler, []() { throw std::runtime_error("boom"); });
            });
        });
        return graph;
    }

    /** @brief Records a graph of one host node that sets @p word to one. */
    Graph record_marker(Runtime& rt, Buffer<int>& buf, int* word)
    {
        Graph graph = rt.graph();
        graph.add_host(Reads{}, Writes(buf), [word]() { *word = 1; });
        return graph;
    }
} // namespace

/** @brief Tests that an asynchronous queue error in step 1 of 3 fails the batch and starts no later step. */
TEST_F(Medium_RunBatch, AnAsynchronousErrorInTheFirstStepStartsNoLaterStep)
{
    auto failing = runtime().buffer<int>(1).value();
    auto marks = runtime().buffer<int>(2).value();
    marks[0] = 0;
    marks[1] = 0;
    Graph first = record_asynchronous_failure(runtime(), failing);
    Graph second = record_marker(runtime(), marks, marks.data());
    Graph third = record_marker(runtime(), marks, marks.data() + 1);

    auto handle = RunBatch().add(first).add(second).add(third).run_async().value();
    const auto report = handle.wait();

    ASSERT_FALSE(report.has_value());
    EXPECT_EQ(report.error().code, ErrorCode::KernelFailed);
    EXPECT_EQ(marks[0], 0);
    EXPECT_EQ(marks[1], 0);
}
#endif
