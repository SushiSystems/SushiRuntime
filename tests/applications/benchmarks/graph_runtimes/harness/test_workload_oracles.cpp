/**************************************************************************/
/* test_workload_oracles.cpp                                              */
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
 * @file test_workload_oracles.cpp
 * @brief Tests the value each workload leaves in its output.
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include "workload_oracles.hpp"

using namespace GraphRuntimes;

/** @brief Tests that a chain of N kernels ends at N times what each of them adds. */
TEST(Small_WorkloadOracles, AChainEndsAtItsLengthTimesItsIncrement)
{
    EXPECT_EQ(expected_chain_tail(256, 1), 256);
    EXPECT_EQ(expected_chain_tail(256, 2), 512);
}

/** @brief Tests that sixteen branches, each its index plus one, join to 1 + 2 + ... + 16. */
TEST(Small_WorkloadOracles, AFanOutJoinsToTheSumOfOneToItsWidth)
{
    EXPECT_EQ(fan_out_input(5), 5);
    EXPECT_EQ(expected_fan_out_join(16), 136);
}

/** @brief Tests that a wavefront cell ends one past its distance from the corner. */
TEST(Small_WorkloadOracles, AWavefrontCellEndsOnePastItsDistance)
{
    EXPECT_FLOAT_EQ(expected_wavefront_cell(2, 3), 6.0f);
}

/** @brief Tests that sixteen stages of 2 x + in, x = 1, from zero end at 32. */
TEST(Small_WorkloadOracles, APipelineEndsAtSixteenTimesTwo)
{
    EXPECT_FLOAT_EQ(expected_pipeline_output(), 32.0f);
}
