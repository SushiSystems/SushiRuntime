/**************************************************************************/
/* test_replay_price.cpp                                                  */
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
 * @file test_replay_price.cpp
 * @brief Tests the predicted step time of a recorded plan and the choice of its idle kernels.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/execution/chain_dag.hpp>
#include <SushiRuntime/execution/every_edge_planner.hpp>
#include <SushiRuntime/execution/lane_plan.hpp>
#include <SushiRuntime/execution/replay_costs.hpp>
#include <SushiRuntime/execution/replay_price.hpp>
#include <SushiRuntime/execution/single_lane_planner.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;

namespace
{
    /** @brief Returns the plan of @p nodes nodes with no dependency, each a root and a sink. */
    LanePlan loose_nodes(std::size_t nodes)
    {
        return EveryEdgePlanner().plan(ChainDag(nodes, {}));
    }

    /** @brief Returns @p nodes node costs of 1000 ns. */
    std::vector<double> thousands(std::size_t nodes)
    {
        return std::vector<double>(nodes, 1000.0);
    }
} // namespace

/**
 * @brief Tests that a chain of four nodes of 1000 ns takes them and the gap of 500 between two
 *        steps.
 */
TEST(Small_ReplayPrice, AChainTakesItsNodesAndTheGap)
{
    ReplayCosts costs;
    costs.launch_ns = 100.0;
    costs.gap_ns = 500.0;

    EXPECT_DOUBLE_EQ(
        replay_price_ns(SingleLanePlanner().plan(ChainDag(4, {})), thousands(4), costs), 4500.0);
}

/** @brief Tests that a launch longer than the nodes is the step, since the device waits for it. */
TEST(Small_ReplayPrice, ALongLaunchIsTheStep)
{
    ReplayCosts costs;
    costs.launch_ns = 10000.0;

    EXPECT_DOUBLE_EQ(
        replay_price_ns(SingleLanePlanner().plan(ChainDag(4, {})), thousands(4), costs), 10000.0);
}

/**
 * @brief Tests that nodes that overlap start one issue time apart: three starts of 100 before the
 *        last 1000.
 */
TEST(Small_ReplayPrice, NodesThatOverlapStartAnIssueTimeApart)
{
    ReplayCosts costs;
    costs.issue_ns = 100.0;

    EXPECT_DOUBLE_EQ(replay_price_ns(loose_nodes(4), thousands(4), costs), 1300.0);
}

/**
 * @brief Tests that three roots past the first add 5000 ns each to nodes that take 1000 and a gap
 *        of 500.
 */
TEST(Small_ReplayPrice, EachRootPastTheFirstAddsToTheStep)
{
    ReplayCosts costs;
    costs.gap_ns = 500.0;
    costs.root_ns = 5000.0;

    EXPECT_DOUBLE_EQ(replay_price_ns(loose_nodes(4), thousands(4), costs), 16500.0);
}

/**
 * @brief Tests that three sinks past the first add 2000 ns each to nodes that take 1000 and a gap
 *        of 500.
 */
TEST(Small_ReplayPrice, EachSinkPastTheFirstAddsToTheStep)
{
    ReplayCosts costs;
    costs.gap_ns = 500.0;
    costs.sink_ns = 2000.0;

    EXPECT_DOUBLE_EQ(replay_price_ns(loose_nodes(4), thousands(4), costs), 7500.0);
}

/**
 * @brief Tests that of three further roots at 5000 ns and three further sinks at 2000 only the
 *        roots add.
 */
TEST(Small_ReplayPrice, OnlyTheDearerEndAddsToTheStep)
{
    ReplayCosts costs;
    costs.root_ns = 5000.0;
    costs.sink_ns = 2000.0;

    EXPECT_DOUBLE_EQ(replay_price_ns(loose_nodes(4), thousands(4), costs), 16000.0);
}

/**
 * @brief Tests that a diamond's second branch and its join each wait one edge of 300: the branch
 *        starts at 1300, ends at 2300, and the join after the later branch ends at 3300.
 */
TEST(Small_ReplayPrice, ANodeWaitsAnEdgeForASourceAnotherNodeContinues)
{
    ReplayCosts costs;
    costs.edge_ns = 300.0;
    const ChainDag diamond(4, {{0, 1}, {0, 2}, {1, 3}, {2, 3}});

    EXPECT_DOUBLE_EQ(replay_price_ns(EveryEdgePlanner().plan(diamond), thousands(4), costs),
                     3300.0);
}

/** @brief Tests that the names of the lanes do not change the price of the same edges. */
TEST(Small_ReplayPrice, LaneLabelsDoNotChangeThePrice)
{
    ReplayCosts costs;
    costs.edge_ns = 300.0;
    costs.issue_ns = 100.0;
    LanePlan plan = EveryEdgePlanner().plan(ChainDag(4, {{0, 1}, {0, 2}, {1, 3}, {2, 3}}));
    const double labelled_ns = replay_price_ns(plan, thousands(4), costs);

    plan.lanes = 1;
    plan.lane_of.assign(4, 0);

    EXPECT_DOUBLE_EQ(replay_price_ns(plan, thousands(4), costs), labelled_ns);
}

/**
 * @brief Tests that four roots of 5000 ns take an opening kernel, which leaves the launch one root:
 *        the kernel and the nodes then take 1000 ns each.
 */
TEST(Small_ReplayPrice, CostlyRootsTakeAnOpeningKernel)
{
    ReplayCosts costs;
    costs.root_ns = 5000.0;
    costs.node_ns = 1000.0;

    const LanePlan plan = with_cheapest_ends(loose_nodes(4), thousands(4), costs);

    EXPECT_TRUE(plan.opens_idle);
    EXPECT_FALSE(plan.closes_idle);
    EXPECT_DOUBLE_EQ(plan.predicted_ns, 2000.0);
}

/** @brief Tests that four sinks of 5000 ns take a closing kernel. */
TEST(Small_ReplayPrice, CostlySinksTakeAClosingKernel)
{
    ReplayCosts costs;
    costs.sink_ns = 5000.0;
    costs.node_ns = 1000.0;

    const LanePlan plan = with_cheapest_ends(loose_nodes(4), thousands(4), costs);

    EXPECT_FALSE(plan.opens_idle);
    EXPECT_TRUE(plan.closes_idle);
    EXPECT_DOUBLE_EQ(plan.predicted_ns, 2000.0);
}

/** @brief Tests that an idle kernel is left out when it saves less than it takes. */
TEST(Small_ReplayPrice, CheapEndsTakeNoKernel)
{
    ReplayCosts costs;
    costs.root_ns = 10.0;
    costs.sink_ns = 10.0;
    costs.node_ns = 1000.0;

    const LanePlan plan = with_cheapest_ends(loose_nodes(4), thousands(4), costs);

    EXPECT_FALSE(plan.opens_idle);
    EXPECT_FALSE(plan.closes_idle);
}

/** @brief Tests that a chain, with one root and one sink, takes no kernel whatever an end costs. */
TEST(Small_ReplayPrice, AChainTakesNoKernel)
{
    ReplayCosts costs;
    costs.root_ns = 1000000.0;
    costs.sink_ns = 1000000.0;

    const LanePlan plan =
        with_cheapest_ends(SingleLanePlanner().plan(ChainDag(4, {})), thousands(4), costs);

    EXPECT_FALSE(plan.opens_idle);
    EXPECT_FALSE(plan.closes_idle);
}
