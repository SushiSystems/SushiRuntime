/**************************************************************************/
/* test_ping_clock.cpp                                                    */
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
 * @file test_ping_clock.cpp
 * @brief Tests the PING token: the round trip it measures, and the limits of the answer.
 * @see tests/extension/cluster_monitor/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <limits>

#include <gtest/gtest.h>

#include <SushiRuntime/core/clock.hpp>

#include <SushiRuntime/cluster_monitor/ping_clock.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

/** @brief Tests that a round trip is measured in whole microseconds of the caller's clock. */
TEST(Small_PingClock, ATokenMeasuresTheMicrosecondsSinceItWasMade)
{
    ManualClock clock(5'000'000);
    const std::uint64_t token = make_ping_token(clock);

    clock.advance(1'234'567);

    EXPECT_EQ(ping_round_trip_micros(clock, token), 1234u);
}

/** @brief Tests that a token a peer made up from the future measures nothing. */
TEST(Small_PingClock, ATokenFromTheFutureMeasuresNothing)
{
    const ManualClock clock(5'000'000);

    EXPECT_EQ(ping_round_trip_micros(clock, make_ping_token(clock) + 1), 0u);
}

/** @brief Tests that a round trip longer than the field holds is reported as the longest. */
TEST(Small_PingClock, ARoundTripTooLongForTheFieldIsTheLongestItHolds)
{
    constexpr std::uint64_t nanoseconds_per_microsecond = 1000;
    constexpr std::uint64_t longest = std::numeric_limits<std::uint32_t>::max();
    ManualClock clock(0);
    const std::uint64_t token = make_ping_token(clock);

    clock.advance((longest + 1) * nanoseconds_per_microsecond);

    EXPECT_EQ(ping_round_trip_micros(clock, token), longest);
}
