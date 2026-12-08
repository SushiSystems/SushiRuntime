/**************************************************************************/
/* test_part_time_buckets.cpp                                             */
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
 * @file test_part_time_buckets.cpp
 * @brief Tests PartTimeBuckets: power-of-two buckets, their weighting, and the curve they give.
 * @see tests/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/partitioning/part_time_buckets.hpp>

#include "support/fake_profile_probe.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Coherence;

namespace
{
    /** @brief Holds the kind the tests measure. */
    const OperationKind K_KIND = OperationKind(7);

    /** @brief Tests that a dispatch lands in the bucket of the power of two below its size, at that power. */
    TEST(Small_PartTimeBuckets, ADispatchLandsInThePowerOfTwoBelowItsSize)
    {
        PartTimeBuckets buckets;
        buckets.record(host_key(1), K_KIND, 1500, 3.0);

        const SpeedCurve curve = buckets.curve(host_key(1), K_KIND);

        ASSERT_EQ(curve.points().size(), 1u);
        EXPECT_DOUBLE_EQ(curve.points()[0].units, 1024.0);
        EXPECT_DOUBLE_EQ(curve.points()[0].seconds, 1024.0 * 3.0 / 1500.0);
    }

    /** @brief Tests that a second sample moves its bucket a quarter of the way. */
    TEST(Small_PartTimeBuckets, ASecondSampleMovesTheBucketAQuarterOfTheWay)
    {
        PartTimeBuckets buckets;
        buckets.record(host_key(1), K_KIND, 1024, 1.0);
        buckets.record(host_key(1), K_KIND, 1024, 5.0);

        EXPECT_DOUBLE_EQ(buckets.curve(host_key(1), K_KIND).seconds(1024.0), 2.0);
    }

    /** @brief Tests that two buckets interpolate between them and take the nearest rate at the edges. */
    TEST(Small_PartTimeBuckets, TwoBucketsInterpolateAndTheEdgesTakeTheNearestRate)
    {
        PartTimeBuckets buckets;
        buckets.record(host_key(1), K_KIND, 1024, 1.0);
        buckets.record(host_key(1), K_KIND, 4096, 2.0);

        const SpeedCurve curve = buckets.curve(host_key(1), K_KIND);

        EXPECT_DOUBLE_EQ(curve.seconds(2560.0), 1.5);
        EXPECT_DOUBLE_EQ(curve.seconds(512.0), 0.5);
        EXPECT_DOUBLE_EQ(curve.seconds(8192.0), 4.0);
    }

    /** @brief Tests that a kind or a device with no sample gives an empty curve and no launch. */
    TEST(Small_PartTimeBuckets, AnUnmeasuredKindGivesAnEmptyCurve)
    {
        PartTimeBuckets buckets;
        buckets.record(host_key(1), K_KIND, 1024, 1.0);

        EXPECT_TRUE(buckets.curve(host_key(1), OperationKind(8)).is_empty());
        EXPECT_TRUE(buckets.curve(host_key(2), K_KIND).is_empty());
        EXPECT_FALSE(buckets.launch_seconds(host_key(1)).has_value());
    }

    /** @brief Tests that launch latency is weighted as a bucket is. */
    TEST(Small_PartTimeBuckets, LaunchLatencyIsWeightedAsABucketIs)
    {
        PartTimeBuckets buckets;
        buckets.record_launch(host_key(1), 0.001);
        buckets.record_launch(host_key(1), 0.005);

        ASSERT_TRUE(buckets.launch_seconds(host_key(1)).has_value());
        EXPECT_DOUBLE_EQ(*buckets.launch_seconds(host_key(1)), 0.002);
    }
} // namespace
