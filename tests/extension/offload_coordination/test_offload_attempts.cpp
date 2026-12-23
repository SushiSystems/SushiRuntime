/**************************************************************************/
/* test_offload_attempts.cpp                                              */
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
 * @file test_offload_attempts.cpp
 * @brief Tests clear_attempts(): a node that ends starts its next run with no dispatch counted.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_state.hpp>

#include <SushiRuntime/offload_coordination/offload_attempts.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

/** @brief Tests that a node at the limit counts no dispatch afterwards. */
TEST(Small_OffloadAttempts, ANodeAtTheLimitCountsAnew)
{
    const sushi_ptr<Internal::Graph::Node> node = make_sushi<Internal::Graph::Node>();
    node->offload().attempts.store(K_MAXIMUM_OFFLOAD_ATTEMPTS);

    clear_attempts(*node);

    EXPECT_EQ(node->offload_state()->attempts.load(), 0u);
}

/** @brief Tests that a node that never could leave is not given a state. */
TEST(Small_OffloadAttempts, ANodeWithoutAStateGetsNone)
{
    const sushi_ptr<Internal::Graph::Node> node = make_sushi<Internal::Graph::Node>();

    clear_attempts(*node);

    EXPECT_EQ(node->offload_state(), nullptr);
}
