/**************************************************************************/
/* test_speed_curve.cpp                                                   */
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
 * @file test_speed_curve.cpp
 * @brief Tests SpeedCurve: interpolation between measured sizes and the nearest rate outside them.
 * @see tests/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/partitioning/speed_curve.hpp>

using namespace SushiRuntime::Internal::Coherence;

namespace
{
    /** @brief Returns a curve of 1 s at 10 units and 4 s at 100 units. */
    SpeedCurve two_points()
    {
        SpeedCurve curve;
        curve.set_point(100.0, 4.0);
        curve.set_point(10.0, 1.0);
        return curve;
    }

    /** @brief Tests that a size between two points is interpolated linearly. */
    TEST(Small_SpeedCurve, ASizeBetweenTwoPointsIsInterpolated)
    {
        EXPECT_DOUBLE_EQ(two_points().seconds(40.0), 2.0);
    }

    /** @brief Tests that a measured size gives its own time, at both edges. */
    TEST(Small_SpeedCurve, AMeasuredSizeGivesItsOwnTime)
    {
        EXPECT_DOUBLE_EQ(two_points().seconds(10.0), 1.0);
        EXPECT_DOUBLE_EQ(two_points().seconds(100.0), 4.0);
    }

    /** @brief Tests that a size below the smallest point takes that point's rate, 0.1 s a unit. */
    TEST(Small_SpeedCurve, BelowTheRangeTheSmallestPointsRateHolds)
    {
        EXPECT_DOUBLE_EQ(two_points().seconds(5.0), 0.5);
    }

    /** @brief Tests that a size above the largest point takes that point's rate, 0.04 s a unit. */
    TEST(Small_SpeedCurve, AboveTheRangeTheLargestPointsRateHolds)
    {
        EXPECT_DOUBLE_EQ(two_points().seconds(200.0), 8.0);
    }

    /** @brief Tests that a second point at a measured size replaces the first. */
    TEST(Small_SpeedCurve, ASecondPointAtOneSizeReplacesTheFirst)
    {
        SpeedCurve curve = two_points();
        curve.set_point(10.0, 2.0);

        EXPECT_EQ(curve.points().size(), 2u);
        EXPECT_DOUBLE_EQ(curve.seconds(10.0), 2.0);
    }

    /** @brief Tests that a scaled curve reads the same time at the scaled size. */
    TEST(Small_SpeedCurve, AScaledCurveReadsTheSameTimeAtTheScaledSize)
    {
        const SpeedCurve rows = two_points().scaled(10.0);

        EXPECT_DOUBLE_EQ(rows.seconds(4.0), 2.0);
        EXPECT_DOUBLE_EQ(SpeedCurve::constant(0.5).seconds(6.0), 3.0);
    }
} // namespace
