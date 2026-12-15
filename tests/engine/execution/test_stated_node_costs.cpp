/**************************************************************************/
/* test_stated_node_costs.cpp                                             */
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
 * @file test_stated_node_costs.cpp
 * @brief Tests StatedNodeCosts, the node costs a test states.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/execution/stated_node_costs.hpp>

using namespace SushiRuntime::Internal::Execution;

/** @brief Tests that each node costs what was stated for its position. */
TEST(Small_StatedNodeCosts, EachNodeCostsWhatWasStatedForIt)
{
    const StatedNodeCosts costs({250.0, 1500.0});

    EXPECT_DOUBLE_EQ(costs.node_ns(0), 250.0);
    EXPECT_DOUBLE_EQ(costs.node_ns(1), 1500.0);
}
