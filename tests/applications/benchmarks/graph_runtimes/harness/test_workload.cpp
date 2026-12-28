/**************************************************************************/
/* test_workload.cpp                                                      */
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
 * @file test_workload.cpp
 * @brief Tests the workload table: names, default sizes, node counts and time units.
 * @author Mustafa Garip
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "workload.hpp"

using namespace GraphRuntimes;

/** @brief Tests that the fan-out and the wavefront alone run nodes side by side. */
TEST(Small_Workload, OnlyTheFanOutAndTheWavefrontRunNodesSideBySide)
{
    EXPECT_FALSE(runs_nodes_side_by_side(Workload::Chain));
    EXPECT_TRUE(runs_nodes_side_by_side(Workload::FanOut));
    EXPECT_TRUE(runs_nodes_side_by_side(Workload::Wavefront));
    EXPECT_FALSE(runs_nodes_side_by_side(Workload::Rebuild));
    EXPECT_FALSE(runs_nodes_side_by_side(Workload::Pipeline));
}

/** @brief Tests that every workload parses back from the name it is written with. */
TEST(Small_Workload, EveryWorkloadParsesBackFromItsName)
{
    for (const Workload workload : every_workload())
        EXPECT_EQ(parse_workload(workload_name(workload)), workload);
}

/** @brief Tests that a name no workload has parses to nothing. */
TEST(Small_Workload, AnUnknownNameParsesToNothing)
{
    EXPECT_FALSE(parse_workload("fanout").has_value());
}

/** @brief Tests that the chain runs the four sizes of the comparison table by default. */
TEST(Small_Workload, TheChainRunsTheFourTableSizes)
{
    const std::vector<WorkloadShape> shapes = default_shapes(Workload::Chain);

    ASSERT_EQ(shapes.size(), 4u);
    EXPECT_EQ(shapes[0].size, 1u);
    EXPECT_EQ(shapes[1].size, 16u);
    EXPECT_EQ(shapes[2].size, 256u);
    EXPECT_EQ(shapes[3].size, 1024u);
}

/** @brief Tests that the rebuild workload alone records and builds its graph every iteration. */
TEST(Small_Workload, OnlyTheRebuildWorkloadRebuildsEveryIteration)
{
    EXPECT_TRUE(rebuilds_every_iteration(Workload::Rebuild));
    EXPECT_FALSE(rebuilds_every_iteration(Workload::Chain));
    EXPECT_FALSE(rebuilds_every_iteration(Workload::Pipeline));
}

/** @brief Tests that every workload's default shapes are its own and not empty. */
TEST(Small_Workload, EveryWorkloadRunsDefaultShapesOfItsOwn)
{
    for (const Workload workload : every_workload())
    {
        const std::vector<WorkloadShape> shapes = default_shapes(workload);
        EXPECT_FALSE(shapes.empty()) << workload_name(workload);
        for (const WorkloadShape& shape : shapes)
            EXPECT_EQ(shape.workload, workload) << workload_name(workload);
    }
}

/** @brief Tests that a chain is timed per node and a pipeline per step. */
TEST(Small_Workload, AChainIsTimedPerNodeAndAPipelinePerStep)
{
    EXPECT_EQ(std::string(time_unit(Workload::Chain)), "us_per_node");
    EXPECT_EQ(std::string(time_unit(Workload::Pipeline)), "us_per_step");
    EXPECT_DOUBLE_EQ(unit_divisor({Workload::Chain, 16, 50}), 800.0);
    EXPECT_DOUBLE_EQ(unit_divisor({Workload::Pipeline, 1024, 5}), 5.0);
}
