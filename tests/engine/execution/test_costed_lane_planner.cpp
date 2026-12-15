/**************************************************************************/
/* test_costed_lane_planner.cpp                                           */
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
 * @file test_costed_lane_planner.cpp
 * @brief Tests CostedLanePlanner, which records a plan on the lane count it predicts fastest.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/execution/chain_dag.hpp>
#include <SushiRuntime/execution/costed_lane_planner.hpp>
#include <SushiRuntime/execution/lane_plan.hpp>
#include <SushiRuntime/execution/replay_costs.hpp>
#include <SushiRuntime/execution/stated_node_costs.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;

namespace
{
    /** @brief Returns four chains of four nodes each, chain c holding positions 4c to 4c + 3. */
    ChainDag four_chains()
    {
        std::vector<ChainDag::Edge> edges;
        for (std::uint32_t chain = 0; chain < 4; ++chain)
            for (std::uint32_t link = 0; link < 3; ++link)
                edges.emplace_back(chain * 4 + link, chain * 4 + link + 1);
        return ChainDag(16, edges);
    }

    /** @brief Returns costs with @p lane_ns per lane, a microsecond per node and no other cost. */
    ReplayCosts costs_with_lane(double lane_ns)
    {
        ReplayCosts costs;
        costs.node_ns = 1000.0;
        costs.lane_ns = lane_ns;
        return costs;
    }

    /** @brief Returns whether kept edges of @p plan lead from @p from to @p to. */
    bool orders(const LanePlan& plan, std::uint32_t from, std::uint32_t to)
    {
        std::vector<bool> reached(plan.lane_of.size(), false);
        reached[from] = true;
        for (const std::uint32_t node : plan.record_order)
            for (const std::uint32_t source : plan.sources_of(node))
                reached[node] = reached[node] || reached[source];
        return reached[to];
    }
} // namespace

/** @brief Tests that four independent chains take four lanes when a lane costs little. */
TEST(Small_CostedLanePlanner, IndependentChainsTakeALaneEachWhenLanesAreCheap)
{
    const StatedNodeCosts nodes(std::vector<double>(16, 1000.0));

    const LanePlan plan = CostedLanePlanner(costs_with_lane(100.0), nodes).plan(four_chains());

    EXPECT_EQ(plan.lanes, 4u);
    EXPECT_DOUBLE_EQ(plan.predicted_ns, 4400.0);
}

/** @brief Tests that the same chains stay on one lane when a lane costs more than a chain. */
TEST(Small_CostedLanePlanner, CostlyLanesKeepOneLane)
{
    const StatedNodeCosts nodes(std::vector<double>(16, 1000.0));

    const LanePlan plan = CostedLanePlanner(costs_with_lane(100000.0), nodes).plan(four_chains());

    EXPECT_EQ(plan.lanes, 1u);
}

/** @brief Tests that a prediction two lane counts share goes to the fewer lanes. */
TEST(Small_CostedLanePlanner, ATiedPredictionKeepsFewerLanes)
{
    const StatedNodeCosts nodes(std::vector<double>(2, 1000.0));

    const LanePlan plan = CostedLanePlanner(costs_with_lane(1000.0), nodes).plan(ChainDag(2, {}));

    EXPECT_EQ(plan.lanes, 1u);
}

/** @brief Tests that every dependency of a diamond holds through the edges of its chosen lanes. */
TEST(Small_CostedLanePlanner, EveryDependencyHoldsOnTheChosenLanes)
{
    const StatedNodeCosts nodes({1000.0, 5000.0, 5000.0, 1000.0});
    const ChainDag diamond(4, {{0, 1}, {0, 2}, {1, 3}, {2, 3}});

    const LanePlan plan = CostedLanePlanner(costs_with_lane(100.0), nodes).plan(diamond);

    EXPECT_EQ(plan.lanes, 2u);
    EXPECT_TRUE(orders(plan, 0, 1));
    EXPECT_TRUE(orders(plan, 0, 2));
    EXPECT_TRUE(orders(plan, 1, 3));
    EXPECT_TRUE(orders(plan, 2, 3));
}
