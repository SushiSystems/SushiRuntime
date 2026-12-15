/**************************************************************************/
/* test_chain_dag.cpp                                                     */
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
 * @file test_chain_dag.cpp
 * @brief Tests ChainDag, the dependencies of a chained plan's nodes as plain data.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/graph/task_graph.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/task_work.hpp>

#include <SushiRuntime/execution/chain_dag.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;
using namespace SushiRuntime::Internal::Graph;

namespace
{
    /** @brief Returns the positions @p dag lists before @p node. */
    std::vector<std::uint32_t> predecessors_of(const ChainDag& dag, std::size_t node)
    {
        const span<const std::uint32_t> before = dag.predecessors(node);
        return std::vector<std::uint32_t>(before.begin(), before.end());
    }

    /** @brief Adds a node to @p graph at plan index @p index. */
    Node& node_at(TaskGraph& graph, std::size_t index)
    {
        Node& node = graph.add_node(TaskWork());
        node.plan_index = index;
        return node;
    }
} // namespace

/** @brief Tests that an edge given twice is one dependency. */
TEST(Small_ChainDag, ARepeatedEdgeCountsOnce)
{
    const ChainDag dag(2, {{0, 1}, {0, 1}});

    EXPECT_EQ(dag.edge_count(), 1u);
    EXPECT_EQ(predecessors_of(dag, 1), (std::vector<std::uint32_t>{0}));
}

/** @brief Tests that the width is the most nodes at one depth, two for a diamond. */
TEST(Small_ChainDag, WidthIsTheMostNodesAtOneDepth)
{
    const ChainDag dag(4, {{0, 1}, {0, 2}, {1, 3}, {2, 3}});

    EXPECT_EQ(dag.width(), 2u);
}

/** @brief Tests that of() keeps a successor later in the order and drops one earlier, which orders two steps. */
TEST(Small_ChainDag, OfKeepsOnlySuccessorsLaterInTheOrder)
{
    TaskGraph graph;
    Node& first = node_at(graph, 4);
    Node& second = node_at(graph, 2);
    Node& third = node_at(graph, 9);
    first.add_successor(&third);
    third.add_successor(&first);
    second.add_successor(&third);

    const ChainDag dag = ChainDag::of({&first, &second, &third});

    EXPECT_EQ(dag.edge_count(), 2u);
    EXPECT_EQ(predecessors_of(dag, 2), (std::vector<std::uint32_t>{0, 1}));
}
