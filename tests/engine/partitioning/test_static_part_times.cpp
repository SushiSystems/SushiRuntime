/**************************************************************************/
/* test_static_part_times.cpp                                             */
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
 * @file test_static_part_times.cpp
 * @brief Tests StaticPartTimes, which prices a part from the static profile alone.
 * @see tests/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/partitioning/static_part_times.hpp>

#include "support/partition_problem_builder.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Coherence;

namespace
{
    /** @brief Tests that a profiled device gets a curve and no launch latency, and an unprofiled one no curve. */
    TEST(Small_StaticPartTimes, GivesAProfiledDeviceACurveAndNoLaunch)
    {
        const StaticPartTimes times(speed_model({1.0}));

        EXPECT_FALSE(times.curve(host_key(1), OperationKinds::K_COMPUTE_BOUND).is_empty());
        EXPECT_TRUE(times.curve(host_key(7), OperationKinds::K_COMPUTE_BOUND).is_empty());
        EXPECT_DOUBLE_EQ(times.launch_seconds(host_key(1)), 0.0);
    }
} // namespace
