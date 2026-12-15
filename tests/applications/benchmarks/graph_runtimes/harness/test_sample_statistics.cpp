/**************************************************************************/
/* test_sample_statistics.cpp                                             */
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
 * @file test_sample_statistics.cpp
 * @brief Tests the order statistics a row reports.
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include "sample_statistics.hpp"

using namespace GraphRuntimes;

/** @brief Tests the percentiles of five samples, interpolated between ranks. */
TEST(Small_SampleStatistics, FiveSamplesGiveTheirInterpolatedPercentiles)
{
    const SampleStatistics statistics = summarize({5.0, 1.0, 4.0, 2.0, 3.0});

    EXPECT_DOUBLE_EQ(statistics.median, 3.0);
    EXPECT_DOUBLE_EQ(statistics.lower_quartile, 2.0);
    EXPECT_DOUBLE_EQ(statistics.upper_quartile, 4.0);
    EXPECT_DOUBLE_EQ(statistics.p95, 4.8);
    EXPECT_DOUBLE_EQ(statistics.minimum, 1.0);
    EXPECT_DOUBLE_EQ(statistics.maximum, 5.0);
    EXPECT_EQ(statistics.count, 5u);
}

/** @brief Tests that the median of an even count lies halfway between the middle two. */
TEST(Small_SampleStatistics, TheMedianOfAnEvenCountIsHalfwayBetweenTheMiddleTwo)
{
    EXPECT_DOUBLE_EQ(summarize({40.0, 10.0, 30.0, 20.0}).median, 25.0);
}

/** @brief Tests that no sample gives a count of zero. */
TEST(Small_SampleStatistics, NoSampleGivesACountOfZero)
{
    EXPECT_EQ(summarize({}).count, 0u);
}
