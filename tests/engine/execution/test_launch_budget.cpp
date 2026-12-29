/**************************************************************************/
/* test_launch_budget.cpp                                                 */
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
 * @file test_launch_budget.cpp
 * @brief Tests launch_steps(), how many steps of a replayed plan one launch runs.
 * @author Mustafa Garip
 */

#include <cstddef>

#include <gtest/gtest.h>

#include <SushiRuntime/graph/chain_plan.hpp>
#include <SushiRuntime/graph/task_graph.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/submit_form.hpp>
#include <SushiRuntime/task/task_work.hpp>

#include <SushiRuntime/execution/launch_budget.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;
using namespace SushiRuntime::Internal::Graph;

namespace
{
    /** @brief The nodes a launch of several steps records at most in these tests. */
    constexpr std::size_t K_BUDGET = 16;

    /** @brief Returns a chain of @p nodes nodes of @p graph, each submitting in @p form. */
    ChainPlan chain_of(TaskGraph& graph, std::size_t nodes, SubmitForm form)
    {
        ChainPlan chain;
        chain.chainable = true;
        for (std::size_t i = 0; i < nodes; ++i)
        {
            Node& node = graph.add_node(TaskWork());
            node.submit_form = form;
            chain.order.push_back(&node);
        }
        return chain;
    }
} // namespace

/** @brief Tests that one launch of a one-node chain runs as many steps as the budget has nodes. */
TEST(Small_LaunchBudget, AOneNodeChainTakesTheBudgetInSteps)
{
    TaskGraph graph;
    const ChainPlan chain = chain_of(graph, 1, SubmitForm::Fixed);

    EXPECT_EQ(launch_steps(chain, K_BUDGET), K_BUDGET);
}

/** @brief Tests that a chain the budget does not divide takes the whole copies that fit. */
TEST(Small_LaunchBudget, AThreeNodeChainTakesTheCopiesThatFitWhole)
{
    TaskGraph graph;
    const ChainPlan chain = chain_of(graph, 3, SubmitForm::Fixed);

    EXPECT_EQ(launch_steps(chain, K_BUDGET), 5u);
}

/** @brief Tests that a chain of half the budget runs two steps a launch. */
TEST(Small_LaunchBudget, AChainOfHalfTheBudgetTakesTwoSteps)
{
    TaskGraph graph;
    const ChainPlan chain = chain_of(graph, K_BUDGET / 2, SubmitForm::Fixed);

    EXPECT_EQ(launch_steps(chain, K_BUDGET), 2u);
}

/** @brief Tests that a chain over half the budget runs one step a launch. */
TEST(Small_LaunchBudget, AChainOverHalfTheBudgetTakesOneStep)
{
    TaskGraph graph;
    const ChainPlan chain = chain_of(graph, K_BUDGET / 2 + 1, SubmitForm::Fixed);

    EXPECT_EQ(launch_steps(chain, K_BUDGET), 1u);
}

/** @brief Tests that a late window runs one step a launch, since its copies would share words. */
TEST(Small_LaunchBudget, ALateWindowTakesOneStep)
{
    TaskGraph graph;
    const ChainPlan chain = chain_of(graph, 1, SubmitForm::LateWindow);

    EXPECT_EQ(launch_steps(chain, K_BUDGET), 1u);
}

/** @brief Tests that a budget of no node runs one step a launch. */
TEST(Small_LaunchBudget, ABudgetOfNoNodeTakesOneStep)
{
    TaskGraph graph;
    const ChainPlan chain = chain_of(graph, 1, SubmitForm::Fixed);

    EXPECT_EQ(launch_steps(chain, 0), 1u);
}
