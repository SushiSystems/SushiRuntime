/**************************************************************************/
/* test_lane_plan.cpp                                                     */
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
 * @file test_lane_plan.cpp
 * @brief Tests plan_on_lanes(), which keeps the edges a lane assignment needs.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/execution/chain_dag.hpp>
#include <SushiRuntime/execution/lane_plan.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;

namespace
{
    /** @brief Returns the sources of the kept edges into @p node. */
    std::vector<std::uint32_t> sources_of(const LanePlan& plan, std::size_t node)
    {
        const span<const std::uint32_t> sources = plan.sources_of(node);
        return std::vector<std::uint32_t>(sources.begin(), sources.end());
    }
} // namespace

/** @brief Tests that a lane keeps an edge from each node to the next one on it. */
TEST(Small_LanePlan, ALaneKeepsEachNodeAfterTheOneBeforeIt)
{
    const ChainDag dag(3, {});

    const LanePlan plan = plan_on_lanes(dag, 1, {0, 0, 0}, {0, 1, 2});

    EXPECT_EQ(sources_of(plan, 1), (std::vector<std::uint32_t>{0}));
    EXPECT_EQ(sources_of(plan, 2), (std::vector<std::uint32_t>{1}));
}

/** @brief Tests that an edge between lanes is kept when nothing else orders its nodes. */
TEST(Small_LanePlan, AnEdgeBetweenLanesIsKeptWhenNothingOrdersIt)
{
    const ChainDag dag(2, {{0, 1}});

    const LanePlan plan = plan_on_lanes(dag, 2, {0, 1}, {0, 1});

    EXPECT_EQ(sources_of(plan, 1), (std::vector<std::uint32_t>{0}));
}

/**
 * @brief Tests that an edge between lanes is pruned when kept edges already order it: 0 -> 3 follows
 *        from 0 before 2 on lane 0 and the kept 2 -> 3.
 */
TEST(Small_LanePlan, AnEdgeKeptEdgesAlreadyOrderIsPruned)
{
    const ChainDag dag(4, {{0, 1}, {1, 2}, {0, 3}, {2, 3}});

    const LanePlan plan = plan_on_lanes(dag, 2, {0, 1, 0, 1}, {0, 1, 2, 3});

    EXPECT_EQ(sources_of(plan, 3), (std::vector<std::uint32_t>{1, 2}));
    EXPECT_EQ(plan.edge_count(), 5u);
}

/**
 * @brief Tests that the nodes no kept edge enters are roots, and the ones no kept edge leaves are
 *        sinks.
 */
TEST(Small_LanePlan, RootsAndSinksAreTheEndsOfTheKeptEdges)
{
    const ChainDag dag(5, {{0, 2}, {1, 2}, {2, 3}, {2, 4}});

    const LanePlan plan = plan_on_lanes(dag, 2, {0, 1, 0, 0, 1}, {0, 1, 2, 3, 4});

    EXPECT_EQ(plan.root_count(), 2u);
    EXPECT_EQ(plan.sinks(), (std::vector<std::uint32_t>{3, 4}));
}

/**
 * @brief Tests that a lane's own order leaves one root and one sink of nodes the plan leaves
 *        unordered.
 */
TEST(Small_LanePlan, OneLaneHasOneRootAndOneSink)
{
    const ChainDag dag(3, {});

    const LanePlan plan = plan_on_lanes(dag, 1, {0, 0, 0}, {0, 1, 2});

    EXPECT_EQ(plan.root_count(), 1u);
    EXPECT_EQ(plan.sinks(), std::vector<std::uint32_t>{2});
}
