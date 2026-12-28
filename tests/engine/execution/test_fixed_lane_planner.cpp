/**************************************************************************/
/* test_fixed_lane_planner.cpp                                            */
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
 * @file test_fixed_lane_planner.cpp
 * @brief Tests FixedLanePlanner, which records a plan on the lane count it was given.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/execution/chain_dag.hpp>
#include <SushiRuntime/execution/fixed_lane_planner.hpp>
#include <SushiRuntime/execution/lane_plan.hpp>
#include <SushiRuntime/execution/replay_costs.hpp>
#include <SushiRuntime/execution/stated_node_costs.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;

namespace
{
    /**
     * @brief Returns the plan of four chains of two nodes on @p lanes lanes, where an edge is dear.
     */
    LanePlan plan_on(std::uint32_t lanes)
    {
        const ChainDag chains(8, {{0, 1}, {2, 3}, {4, 5}, {6, 7}});
        const StatedNodeCosts nodes(std::vector<double>(8, 1000.0));
        ReplayCosts costs;
        costs.edge_ns = 100000.0;
        return FixedLanePlanner(lanes, costs, nodes).plan(chains);
    }
} // namespace

/** @brief Tests that a plan takes the lanes asked for, though another count is predicted faster. */
TEST(Small_FixedLanePlanner, APlanTakesTheLanesAskedFor)
{
    const LanePlan plan = plan_on(2);

    EXPECT_EQ(plan.lanes, 2u);
    EXPECT_EQ(plan.root_count(), 2u);
    EXPECT_EQ(plan.layout, RecordedLayout::FixedLanes);
}

/** @brief Tests that a plan asked for more lanes than it has chains takes one a chain. */
TEST(Small_FixedLanePlanner, APlanTakesNoLaneItHasNoNodesFor)
{
    EXPECT_EQ(plan_on(64).lanes, 4u);
}
