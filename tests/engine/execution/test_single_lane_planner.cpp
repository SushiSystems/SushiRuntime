/**************************************************************************/
/* test_single_lane_planner.cpp                                           */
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
 * @file test_single_lane_planner.cpp
 * @brief Tests SingleLanePlanner, which records a plan's nodes as one lane.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/execution/chain_dag.hpp>
#include <SushiRuntime/execution/lane_plan.hpp>
#include <SushiRuntime/execution/single_lane_planner.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;

/** @brief Tests that a diamond on one lane keeps one edge into each node, from the node before it. */
TEST(Small_SingleLanePlanner, EveryNodeFollowsTheOneBeforeIt)
{
    const ChainDag dag(4, {{0, 1}, {0, 2}, {1, 3}, {2, 3}});

    const LanePlan plan = SingleLanePlanner().plan(dag);

    EXPECT_EQ(plan.lanes, 1u);
    EXPECT_EQ(plan.edge_count(), 3u);
    EXPECT_EQ(plan.edge_sources, (std::vector<std::uint32_t>{0, 1, 2}));
}
