/**************************************************************************/
/* test_profile_store.cpp                                                 */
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
 * @file test_profile_store.cpp
 * @brief Tests that ProfileStore folds what any session measured into the one model every session reads.
 * @see tests/engine/partition_session/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <cstdint>
#include <memory>
#include <thread>
#include <vector>

#include <SushiRuntime/device_profile/dispatch_observation.hpp>
#include <SushiRuntime/partition_session/profile_store.hpp>
#include <SushiRuntime/partitioning/list_scheduling_partitioner.hpp>
#include <SushiRuntime/partitioning/time_objective.hpp>

#include "support/partition_problem_builder.hpp"
#include "rebalancing_parts.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Coherence;

namespace
{
    TEST(Small_ProfileStore, AStoreOverNoModelHoldsNone)
    {
        const ProfileStore store(nullptr);

        EXPECT_EQ(store.model(), nullptr);
    }

    TEST(Small_ProfileStore, AFoldReplacesTheModelEveryReaderSees)
    {
        ProfileStore store(speed_model({1.0, 1.0}));
        const std::shared_ptr<const CostModel> before = store.model();

        const std::shared_ptr<const CostModel> folded = store.fold(step_dispatches({{host_key(2), 2.5}}));

        EXPECT_NE(folded, before);
        EXPECT_EQ(store.model(), folded);
        // 1000 operations in 2.5 s with no bytes is 400 operations a second; the entry at 2000 moves a quarter of the way.
        EXPECT_EQ(store.model()->profiles().find(host_key(2))->base_throughput, smoothed_throughput(2000.0, 400.0));
        EXPECT_EQ(before->profiles().find(host_key(2))->base_throughput,
                  speed_model({1.0, 1.0})->profiles().find(host_key(2))->base_throughput);
    }

    TEST(Small_ProfileStore, AFoldOfNothingKeepsTheModel)
    {
        ProfileStore store(speed_model({1.0, 1.0}));
        const std::shared_ptr<const CostModel> before = store.model();

        EXPECT_EQ(store.fold({}), before);
    }

    TEST(Small_ProfileStore, ASeedFillsOnlyAStoreThatHoldsNoModel)
    {
        ProfileStore empty(nullptr);
        ProfileStore filled(speed_model({1.0}));
        const std::shared_ptr<const CostModel> before = filled.model();

        EXPECT_TRUE(empty.seed(speed_model({2.0})));
        EXPECT_NE(empty.model(), nullptr);
        EXPECT_FALSE(filled.seed(speed_model({2.0})));
        EXPECT_EQ(filled.model(), before);
    }

    TEST(Small_ProfileStore, AnUnmeasuredKindUsesTheStaticProfile)
    {
        const ProfileStore store(speed_model({1.0}));

        // round_profile(1.0) runs a generic kind at 2000 and a compute-bound one at 8000 operations a second.
        EXPECT_DOUBLE_EQ(store.curve(host_key(1), OperationKinds::K_GENERIC).seconds(1000.0), 0.5);
        EXPECT_DOUBLE_EQ(store.curve(host_key(1), OperationKinds::K_COMPUTE_BOUND).seconds(1000.0), 0.125);
        EXPECT_TRUE(store.curve(host_key(9), OperationKinds::K_GENERIC).is_empty());
    }

    TEST(Small_ProfileStore, AFoldedDispatchIsReadFromItsSizeBucket)
    {
        ProfileStore store(speed_model({1.0}));

        // step_dispatches gives eight dispatches of 125 operations, each 2.5 / 8 = 0.3125 s.
        static_cast<void>(store.fold(step_dispatches({{host_key(1), 2.5}})));

        EXPECT_DOUBLE_EQ(store.curve(host_key(1), OperationKinds::K_GENERIC).seconds(125.0), 0.3125);
        NodeCost cost;
        cost.operations = 250;
        ASSERT_TRUE(store.dispatch_seconds(host_key(1), cost).has_value());
        EXPECT_DOUBLE_EQ(*store.dispatch_seconds(host_key(1), cost), 0.625);
    }

    TEST(Small_ProfileStore, TwoSessionsFoldingAtOnceBothReachTheModel)
    {
        ProfileStore store(speed_model({1.0, 1.0}));

        std::thread first([&store]() { static_cast<void>(store.fold(step_dispatches({{host_key(1), 2.5}}))); });
        std::thread second([&store]() { static_cast<void>(store.fold(step_dispatches({{host_key(2), 2.5}}))); });
        first.join();
        second.join();

        EXPECT_EQ(store.model()->profiles().find(host_key(1))->base_throughput, smoothed_throughput(2000.0, 400.0));
        EXPECT_EQ(store.model()->profiles().find(host_key(2))->base_throughput, smoothed_throughput(2000.0, 400.0));
    }

    /** @brief Returns one observation of operations that took seconds on device, as a part. */
    DispatchObservation part_time(const DeviceKey& device, std::uint64_t operations, double seconds)
    {
        NodeCost cost;
        cost.operations = operations;
        return DispatchObservation{device, cost, seconds, true};
    }

    /**
     * @brief Tests that the partitioner over the store sizes a split by the part times fed to it.
     *
     * The static profiles run both devices at one speed; the fed parts run 10 000 operations in 1 s on the
     * first and in 3 s on the second, so the 100 rows of 10 000 operations go 75 to 25.
     */
    TEST(Small_ProfileStore, APartitionerOverTheStoreSharesASplitByTheFedPartTimes)
    {
        const auto store = std::make_shared<ProfileStore>(speed_model({1.0, 1.0}));
        static_cast<void>(store->fold({part_time(host_key(1), 10000, 1.0), part_time(host_key(2), 10000, 3.0)}));
        PartitionProblem problem;
        add_devices(problem, 2);
        PartitionNode node;
        node.cost.operations = 1000000;
        node.writes.push_back(add_buffer(problem, 100));
        problem.nodes.push_back(node);
        problem.nodes[0].split = sliced_split(problem, 0, 0, 100);

        const Result<PartitionAssignment, PartitionRefusal> result =
            ListSchedulingPartitioner(store->model(), store, std::make_shared<const TimeObjective>()).partition(problem);

        ASSERT_TRUE(result.has_value());
        ASSERT_EQ(result.value().splits.size(), 1u);
        ASSERT_EQ(result.value().splits[0].parts.size(), 2u);
        EXPECT_EQ(result.value().splits[0].parts[0].part.end, 75u);
    }
} // namespace
