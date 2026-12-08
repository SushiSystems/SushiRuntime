/**************************************************************************/
/* test_region_composer.cpp                                               */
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
 * @file test_region_composer.cpp
 * @brief Tests the boundary edges the region composer keeps and what a throwing commit leaves.
 * @see tests/surface/api/graph/plumbing/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <functional>
#include <memory>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/runtime/host_runtime_config.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>
#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/placement/placement_rules.hpp>

#include "hooked_copy_task.hpp"
#include "refusing_fill.hpp"
#include "support/host_runtime.hpp"

using namespace SushiRuntime;

/** @brief Tests the entry and exit pins of a region and the cross-region edges made from them. */
namespace BoundaryAccessTests
{
    namespace
    {
        /** @brief Number of elements of the buffer the edge tests slice. */
        constexpr std::size_t K_ELEMENTS = 20;
    } // namespace

    /** @brief Fixture of the boundary tests, which run on a host runtime. */
    class Small_BoundaryAccess : public TestSupport::HostRuntimeTest
    {
    };

    /** @brief Tests that an earlier region's writer orders a reader its predecessor half covers. */
    TEST_F(Small_BoundaryAccess, AnEarlierWriterOrdersAReaderItsPredecessorHalfCovers)
    {
        const Runtime& rt = runtime();

        auto shared = rt.buffer<int>(K_ELEMENTS).value();
        auto total = rt.buffer<int>(1).value();
        for (std::size_t i = 0; i < K_ELEMENTS; ++i)
            shared[i] = 0;
        total[0] = 0;
        int* cells = shared.data();
        int* sum = total.data();

        auto world = rt.dynamic_graph();
        world.region(1).add_host(Reads{}, Writes(shared.region({15, 5})),
                                 [cells]() { for (std::size_t i = 15; i < 20; ++i) cells[i] = 7; })
                       .name("w");
        world.region(2).add_host(Reads{}, Writes(shared.region({0, 10})),
                                 [cells]() { for (std::size_t i = 0; i < 10; ++i) cells[i] = 1; })
                       .name("p");
        world.region(2).add_host(Reads(shared.region({5, 15})), Writes(total),
                                 [cells, sum]()
                                 {
                                     int read = 0;
                                     for (std::size_t i = 5; i < 20; ++i) read += cells[i];
                                     sum[0] = read;
                                 })
                       .name("q");
        world.run().value();

        EXPECT_EQ(total[0], 5 * 1 + 5 * 0 + 5 * 7);
    }

    /** @brief Tests that a reader whose predecessor fully covers its range still reads what the earlier writer left. */
    TEST_F(Small_BoundaryAccess, AReaderItsPredecessorCoversStillReadsTheNewestValues)
    {
        const Runtime& rt = runtime();

        auto shared = rt.buffer<int>(K_ELEMENTS).value();
        auto total = rt.buffer<int>(1).value();
        for (std::size_t i = 0; i < K_ELEMENTS; ++i)
            shared[i] = 0;
        total[0] = 0;
        int* cells = shared.data();
        int* sum = total.data();

        auto world = rt.dynamic_graph();
        world.region(1).add_host(Reads{}, Writes(shared.region({15, 5})),
                                 [cells]() { for (std::size_t i = 15; i < 20; ++i) cells[i] = 7; })
                       .name("w");
        world.region(2).add_host(Reads{}, Writes(shared),
                                 [cells]() { for (std::size_t i = 0; i < 20; ++i) cells[i] += 1; })
                       .name("p");
        world.region(2).add_host(Reads(shared.region({5, 15})), Writes(total),
                                 [cells, sum]()
                                 {
                                     int read = 0;
                                     for (std::size_t i = 5; i < 20; ++i) read += cells[i];
                                     sum[0] = read;
                                 })
                       .name("q");
        world.run().value();

        EXPECT_EQ(total[0], 10 * 1 + 5 * 8);
    }

    /** @brief Tests that an earlier region's reader orders a writer whose predecessor only reads. */
    TEST_F(Small_BoundaryAccess, AnEarlierReaderOrdersAWriterBehindAReadingPredecessor)
    {
        const Runtime& rt = runtime();

        auto shared = rt.buffer<int>(K_ELEMENTS).value();
        auto early = rt.buffer<int>(1).value();
        auto late = rt.buffer<int>(1).value();
        for (std::size_t i = 0; i < K_ELEMENTS; ++i)
            shared[i] = 3;
        early[0] = 0;
        late[0] = 0;
        int* cells = shared.data();
        int* first = early.data();
        int* second = late.data();

        auto world = rt.dynamic_graph();
        world.region(1).add_host(Reads(shared.region({0, 10})), Writes(early),
                                 [cells, first]() { first[0] = cells[0]; })
                       .name("r");
        world.region(2).add_host(Reads(shared.region({0, 10})), Writes(late),
                                 [cells, second]() { second[0] = cells[0]; })
                       .name("p");
        world.region(2).add_host(Reads{}, Writes(shared.region({0, 10})),
                                 [cells]() { for (std::size_t i = 0; i < 10; ++i) cells[i] = 9; })
                       .name("q");
        world.run().value();

        EXPECT_EQ(early[0], 3);
        EXPECT_EQ(late[0], 3);
    }
} // namespace BoundaryAccessTests

/** @brief Tests what a DynamicGraph keeps when the commit of its regions throws. */
namespace RegionCommitTests
{
    namespace
    {
        /** @brief Number of elements of every buffer in this file. */
        constexpr std::size_t K_ELEMENTS = 8;

        /** @brief Message of the exception the refused copy of a task throws. */
        constexpr const char* K_BUILD_FAILURE = "the task refused to build";

        /** @brief Copies K_ELEMENTS elements from one buffer to another. */
        void copy_elements(const int* from, int* to)
        {
            for (std::size_t i = 0; i < K_ELEMENTS; ++i)
                to[i] = from[i];
        }
    } // namespace

    /** @brief Fixture of the commit tests, which run on a host runtime. */
    class Small_RegionCommit : public TestSupport::HostRuntimeTest
    {
    };

    /** @brief Tests that a commit whose region build throws composes nothing, and a retry leaves the values of every region. */
    TEST_F(Small_RegionCommit, AThrowingRegionBuildComposesNothingAndARetryKeepsEveryRegionsValues)
    {
        const Runtime& rt = runtime();

        auto shared = rt.buffer<int>(K_ELEMENTS).value();
        auto out_b = rt.buffer<int>(K_ELEMENTS).value();
        auto out_c = rt.buffer<int>(K_ELEMENTS).value();
        auto own_d = rt.buffer<int>(K_ELEMENTS).value();
        for (std::size_t i = 0; i < K_ELEMENTS; ++i)
        {
            shared[i] = 0;
            out_b[i] = 0;
            out_c[i] = 0;
            own_d[i] = 0;
        }
        int* ps = shared.data();
        int* pb = out_b.data();
        int* pc = out_c.data();
        int* pd = own_d.data();

        auto world = rt.dynamic_graph();
        world.region(0).add_host(Reads{}, Writes(shared),
                                 [ps]() { for (std::size_t i = 0; i < K_ELEMENTS; ++i) ps[i] += 1; })
                       .name("a");
        world.region(1).add_host(Reads(shared), Writes(out_b),
                                 [ps, pb]() { copy_elements(ps, pb); })
                       .name("b");
        world.region(2).add_host(Reads(shared), Writes(out_c),
                                 [ps, pc]() { copy_elements(ps, pc); })
                       .name("c");
        world.run().value();
        const std::size_t composed = world.compose_count();

        const auto refuses = std::make_shared<bool>(true);
        world.drop(1);
        world.region(3).add_host(Reads{}, Writes(own_d),
                                 Testing::RefusingFill(refuses, K_BUILD_FAILURE, pd, K_ELEMENTS, 5));

        const auto failed = world.run();
        ASSERT_FALSE(failed.has_value());
        EXPECT_EQ(failed.error().code, ErrorCode::CompileFailed);
        EXPECT_EQ(world.compose_count(), composed) << "a commit that threw composed nothing";

        *refuses = false;
        const auto retried = world.run();
        ASSERT_TRUE(retried.has_value());
        EXPECT_EQ(world.compose_count(), composed + 1);

        for (std::size_t i = 0; i < K_ELEMENTS; ++i)
        {
            ASSERT_EQ(shared[i], 2) << "at i=" << i;
            ASSERT_EQ(out_c[i], 2) << "at i=" << i;
            ASSERT_EQ(out_b[i], 1) << "the dropped region ran once, at i=" << i;
            ASSERT_EQ(own_d[i], 5) << "at i=" << i;
        }
    }

    /** @brief Tests that a rule change made inside a commit makes the next run compose again. */
    TEST_F(Small_RegionCommit, Regression_ARuleChangeDuringACommitComposesOnTheNextRun)
    {
        const Runtime& rt = runtime();
        auto target = rt.buffer<int>(1).value();
        const auto hook = std::make_shared<std::function<void()>>();
        auto world = rt.dynamic_graph();
        world.region(0).add_host(Reads{}, Writes(target), Testing::HookedCopyTask(hook));

        bool changed = false;
        *hook = [&rt, &changed]()
        { changed = static_cast<bool>(rt.set_placement_rules(PlacementRules{})); };
        ASSERT_TRUE(world.run());
        ASSERT_TRUE(changed) << "the commit copied the task and the change was accepted";
        const std::size_t composed = world.compose_count();

        ASSERT_TRUE(world.run());
        EXPECT_EQ(world.compose_count(), composed + 1)
            << "the commit tagged the rules it read with the newer generation";
        ASSERT_TRUE(world.run());
        EXPECT_EQ(world.compose_count(), composed + 1);
    }
} // namespace RegionCommitTests

/** @brief Tests that the order the composer submits nodes in is a function of the graph alone. */
namespace SubmissionOrderTests
{
    namespace
    {
        /** @brief Number of buffers, and of regions, the graph records. */
        constexpr std::size_t K_BUFFERS = 10;

        /** @brief Number of fresh runtimes the order is compared across. */
        constexpr std::size_t K_RUNS = 100;

        /**
         * @brief Runs a graph of K_BUFFERS regions on a fresh runtime and returns the order its
         *        tasks ran in.
         *
         * Each region writes its own buffer, so the tasks are independent roots and the seeded
         * executor orders them by the order the plan submitted them.
         */
        [[nodiscard]] std::vector<std::size_t> run_once()
        {
            HostRuntimeConfig config;
            config.executor = std::make_shared<SeededExecutor>(TestSupport::K_HOST_RUNTIME_SEED);
            config.clock = std::make_shared<ManualClock>();
            Runtime runtime = Runtime::create_host(config).value();

            std::vector<Buffer<int>> buffers;
            buffers.reserve(K_BUFFERS);
            for (std::size_t i = 0; i < K_BUFFERS; ++i)
                buffers.push_back(runtime.buffer<int>(1).value());

            std::vector<std::size_t> order;
            auto world = runtime.dynamic_graph();
            for (std::size_t i = 0; i < K_BUFFERS; ++i)
                world.region(static_cast<int>(i + 1))
                    .add_host(Reads{}, Writes(buffers[i]), [&order, i]() { order.push_back(i); });
            world.run().value();
            return order;
        }
    } // namespace

    /** @brief Fixture of the submission order tests; each test builds its own runtimes. */
    class Medium_SubmissionOrder : public ::testing::Test
    {
    };

    /** @brief Tests that ten buffers submit in the same order on every fresh runtime. */
    TEST_F(Medium_SubmissionOrder, AGraphWithTenBuffersSubmitsInTheSameOrderAcross100Runs)
    {
        const std::vector<std::size_t> first = run_once();
        ASSERT_EQ(first.size(), K_BUFFERS);
        for (std::size_t run = 1; run < K_RUNS; ++run)
            ASSERT_EQ(run_once(), first) << "run " << run;
    }
} // namespace SubmissionOrderTests
