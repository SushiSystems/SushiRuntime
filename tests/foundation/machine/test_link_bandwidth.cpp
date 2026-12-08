/**************************************************************************/
/* test_link_bandwidth.cpp                                                */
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
 * @file test_link_bandwidth.cpp
 * @brief Tests weighted_bandwidth().
 * @see tests/foundation/machine/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/machine/link_bandwidth.hpp>

using namespace SushiRuntime;

namespace
{
    /** @brief Tests that the first transfer sets the bandwidth and a later one weighs in by a quarter. */
    TEST(Small_WeightedBandwidth, FirstSetsThenAQuarterWeighsIn)
    {
        EXPECT_DOUBLE_EQ(weighted_bandwidth(0.0, 1000, 1.0), 1000.0);
        EXPECT_DOUBLE_EQ(weighted_bandwidth(1000.0, 2000, 1.0), 1250.0);
    }

    /** @brief Tests that a transfer of no bytes or no time leaves the bandwidth as it was. */
    TEST(Small_WeightedBandwidth, AnEmptyTransferChangesNothing)
    {
        EXPECT_DOUBLE_EQ(weighted_bandwidth(500.0, 0, 1.0), 500.0);
        EXPECT_DOUBLE_EQ(weighted_bandwidth(500.0, 10, 0.0), 500.0);
    }
} // namespace
