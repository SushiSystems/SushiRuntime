/**************************************************************************/
/* test_work_sharing.cpp                                                  */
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
 * @file test_work_sharing.cpp
 * @brief Tests how ListSchedulingPartitioner cuts a node between this machine and an executor behind a link.
 * @see tests/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/partitioning/executor_link.hpp>
#include <SushiRuntime/partitioning/list_scheduling_partitioner.hpp>
#include <SushiRuntime/partitioning/objective_for.hpp>
#include <SushiRuntime/partitioning/static_part_times.hpp>

#include "support/partition_problem_builder.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Coherence;

namespace
{
    /** @brief Returns one node of 1 000 000 operations over devices devices that writes 100 bytes and declares a split of 100 rows. */
    PartitionProblem divisible_node(std::size_t devices = 2)
    {
        PartitionProblem problem;
        add_devices(problem, devices);
        PartitionNode node;
        node.cost.operations = 1000000;
        node.writes.push_back(add_buffer(problem, 100));
        problem.nodes.push_back(node);
        problem.nodes[0].split = sliced_split(problem, 0, 0, 100);
        return problem;
    }

    /** @brief Returns the assignment of problem by a partitioner over costs that sizes from static rates under sharing. */
    PartitionAssignment planned(const PartitionProblem& problem, std::shared_ptr<const CostModel> costs,
                                WorkSharing sharing)
    {
        const auto times = std::make_shared<const StaticPartTimes>(costs);
        Result<PartitionAssignment, PartitionRefusal> result =
            ListSchedulingPartitioner(std::move(costs), times, objective_for(sharing)).partition(problem);
        EXPECT_TRUE(result.has_value());
        return result.has_value() ? result.value() : PartitionAssignment{};
    }

    /** @brief Returns the rows the second device's part holds when it is reached over a link of bytes_per_second. */
    std::uint64_t remote_rows(double bytes_per_second)
    {
        PartitionProblem problem = divisible_node();
        problem.devices[1].link = std::make_shared<const MeasuredLink>(0.0, bytes_per_second);

        const PartitionAssignment assignment = planned(problem, speed_model({1.0, 1.0}), WorkSharing::Time);

        EXPECT_EQ(assignment.splits.size(), 1u);
        if (assignment.splits.empty() || assignment.splits[0].parts.size() != 2)
            return 0;
        return assignment.splits[0].parts[1].part.end - assignment.splits[0].parts[1].part.begin;
    }

    /**
     * @brief Tests that a remote executor's share shrinks as its link slows.
     *
     * A row computes in 5 s on either device and carries one byte. At 10^12 bytes a second the link costs
     * nothing and the rows go 50 to 50; at 0.25 bytes a second a row costs 4 s more remotely, so the
     * remote device takes 36 rows: 324 s against 320 s on the local one.
     */
    TEST(Small_ListSchedulingPartitioner, ARemoteExecutorsShareShrinksAsItsLinkSlows)
    {
        EXPECT_EQ(remote_rows(1.0e12), 50u);
        EXPECT_EQ(remote_rows(0.25), 36u);
    }

    /**
     * @brief Tests that a local split gives an executor behind a link no part.
     *
     * Of two equal local devices and one behind a free link, the local two halve the rows; with one local
     * device the node stays whole on it.
     */
    TEST(Small_ListSchedulingPartitioner, Regression_ALocalSplitGivesNoPartToAnExecutorBehindALink)
    {
        const auto free_link = std::make_shared<const MeasuredLink>(0.0, 1.0e12);
        PartitionProblem three = divisible_node(3);
        three.devices[2].link = free_link;
        three.nodes[0].split->is_local = true;
        PartitionProblem two = divisible_node(2);
        two.devices[1].link = free_link;
        two.nodes[0].split->is_local = true;

        const PartitionAssignment shared = planned(three, speed_model({1.0, 1.0, 1.0}), WorkSharing::Time);
        const PartitionAssignment whole = planned(two, speed_model({1.0, 1.0}), WorkSharing::Time);

        ASSERT_EQ(shared.splits.size(), 1u);
        ASSERT_EQ(shared.splits[0].parts.size(), 2u);
        EXPECT_EQ(shared.splits[0].parts[0].part.end, 50u);
        EXPECT_EQ(shared.splits[0].parts[0].executor, three.devices[0].executor);
        EXPECT_EQ(shared.splits[0].parts[1].executor, three.devices[1].executor);
        EXPECT_TRUE(whole.splits.empty());
        ASSERT_EQ(whole.node_devices.size(), 1u);
        EXPECT_EQ(whole.node_devices[0], two.devices[0].executor);
    }
} // namespace
