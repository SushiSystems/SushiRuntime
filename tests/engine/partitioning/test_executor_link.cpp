/**************************************************************************/
/* test_executor_link.cpp                                                 */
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
 * @file test_executor_link.cpp
 * @brief Tests MeasuredLink.
 * @see tests/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <cmath>

#include <gtest/gtest.h>

#include <SushiRuntime/partitioning/executor_link.hpp>

using namespace SushiRuntime::Internal::Coherence;

namespace
{
    /** @brief Tests that a measured link charges its latency plus the bytes over its bandwidth. */
    TEST(Small_MeasuredLink, ChargesLatencyPlusBytesOverBandwidth)
    {
        EXPECT_DOUBLE_EQ(MeasuredLink(0.5, 100.0).transfer_seconds(200), 2.5);
    }

    /** @brief Tests that a measured link charges nothing for no bytes. */
    TEST(Small_MeasuredLink, ChargesNothingForNoBytes)
    {
        EXPECT_DOUBLE_EQ(MeasuredLink(0.5, 100.0).transfer_seconds(0), 0.0);
    }

    /** @brief Tests that a link with no bandwidth never finishes a transfer. */
    TEST(Small_MeasuredLink, WithNoBandwidthNeverFinishes)
    {
        EXPECT_TRUE(std::isinf(MeasuredLink(0.0, 0.0).transfer_seconds(1)));
    }
} // namespace
