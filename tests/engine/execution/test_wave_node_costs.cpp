/**************************************************************************/
/* test_wave_node_costs.cpp                                               */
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
 * @file test_wave_node_costs.cpp
 * @brief Tests WaveNodeCosts, node costs counted in waves of the device's resident work-items.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/report/dispatch_width.hpp>

#include <SushiRuntime/execution/wave_node_costs.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;

/** @brief Tests that a node costs one node cost per started wave, and an unknown width one wave. */
TEST(Small_WaveNodeCosts, ANodeCostsOneNodeCostPerStartedWave)
{
    const WaveNodeCosts costs({1, 1024, 1025, K_WIDTH_UNKNOWN}, 1000.0, 1024);

    EXPECT_DOUBLE_EQ(costs.node_ns(0), 1000.0);
    EXPECT_DOUBLE_EQ(costs.node_ns(1), 1000.0);
    EXPECT_DOUBLE_EQ(costs.node_ns(2), 2000.0);
    EXPECT_DOUBLE_EQ(costs.node_ns(3), 1000.0);
}
