/**************************************************************************/
/* test_connect_schedule.cpp                                              */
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
 * @file test_connect_schedule.cpp
 * @brief Tests ConnectSchedule: how the wait grows, starts over and ends.
 * @see tests/extension/frame_transport/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstdint>
#include <optional>

#include <gtest/gtest.h>

#include <SushiRuntime/frame_transport/connect_schedule.hpp>

using namespace SushiRuntime::Distributed;
using std::chrono::milliseconds;

namespace
{
    /** @brief Returns the reading of a clock that started at one hour, @p after later. */
    constexpr std::uint64_t at(milliseconds after)
    {
        return static_cast<std::uint64_t>(
            std::chrono::nanoseconds(std::chrono::hours(1) + after).count());
    }

    /** @brief Returns limits of 100 ms, doubling up to 400 ms, with the given limit. */
    ConnectScheduleOptions limits(milliseconds connect_timeout = milliseconds(0))
    {
        ConnectScheduleOptions options;
        options.connect_timeout = connect_timeout;
        options.backoff_initial = milliseconds(100);
        options.backoff_ceiling = milliseconds(400);
        return options;
    }
} // namespace

/** @brief Tests that each failed attempt doubles the wait until it reaches the ceiling. */
TEST(Small_ConnectSchedule, TheWaitDoublesUpToTheCeiling)
{
    ConnectSchedule schedule(limits(), at(milliseconds(0)));

    EXPECT_EQ(schedule.on_failed(at(milliseconds(1))), milliseconds(100));
    EXPECT_EQ(schedule.on_failed(at(milliseconds(2))), milliseconds(200));
    EXPECT_EQ(schedule.on_failed(at(milliseconds(3))), milliseconds(400));
    EXPECT_EQ(schedule.on_failed(at(milliseconds(4))), milliseconds(400));
    EXPECT_EQ(schedule.attempts(), 4u);
}

/** @brief Tests that the attempts end at the limit, and the wait before it ends just past it. */
TEST(Small_ConnectSchedule, TheAttemptsEndWhenTheTimeForTheFirstConnectionIsOver)
{
    ConnectSchedule schedule(limits(milliseconds(150)), at(milliseconds(0)));

    EXPECT_EQ(schedule.on_failed(at(milliseconds(0))), milliseconds(100));
    EXPECT_EQ(schedule.on_failed(at(milliseconds(100))), milliseconds(51));
    EXPECT_EQ(schedule.on_failed(at(milliseconds(151))), std::nullopt);
}

/** @brief Tests that the limit is over with the first connection. */
TEST(Small_ConnectSchedule, TheLimitDoesNotApplyAfterTheFirstConnection)
{
    ConnectSchedule schedule(limits(milliseconds(150)), at(milliseconds(0)));
    schedule.on_connected(at(milliseconds(10)));

    EXPECT_EQ(schedule.on_lost(at(milliseconds(20))), milliseconds(100));
    EXPECT_EQ(schedule.on_failed(at(milliseconds(5000))), milliseconds(200));
}

/** @brief Tests that a connection as long as the ceiling starts the backoff over. */
TEST(Small_ConnectSchedule, ALongConnectionStartsTheBackoffOver)
{
    ConnectSchedule schedule(limits(), at(milliseconds(0)));
    EXPECT_EQ(schedule.on_failed(at(milliseconds(0))), milliseconds(100));
    EXPECT_EQ(schedule.on_failed(at(milliseconds(100))), milliseconds(200));
    schedule.on_connected(at(milliseconds(300)));

    EXPECT_EQ(schedule.on_lost(at(milliseconds(700))), milliseconds(100));
    EXPECT_EQ(schedule.attempts(), 0u);
}

/** @brief Tests that a master that drops each connection at once is not tried without a pause. */
TEST(Small_ConnectSchedule, AShortConnectionKeepsTheBackoff)
{
    ConnectSchedule schedule(limits(), at(milliseconds(0)));
    EXPECT_EQ(schedule.on_failed(at(milliseconds(0))), milliseconds(100));
    schedule.on_connected(at(milliseconds(100)));

    EXPECT_EQ(schedule.on_lost(at(milliseconds(499))), milliseconds(200));
}

/** @brief Tests that the first loss is the end when reconnecting is off. */
TEST(Small_ConnectSchedule, ALossIsTheEndWhenReconnectingIsOff)
{
    ConnectScheduleOptions options = limits();
    options.reconnect = false;
    ConnectSchedule schedule(options, at(milliseconds(0)));
    schedule.on_connected(at(milliseconds(1)));

    EXPECT_EQ(schedule.on_lost(at(milliseconds(2))), std::nullopt);
}

/** @brief Tests that a wrong answer is the end for an endpoint that never connected. */
TEST(Small_ConnectSchedule, AWrongAnswerBeforeTheFirstConnectionIsTheEnd)
{
    ConnectSchedule schedule(limits(), at(milliseconds(0)));

    EXPECT_EQ(schedule.on_refused(at(milliseconds(1))), std::nullopt);
}

namespace
{
    /** @brief Returns a schedule whose endpoint connected and lost its master at 0 ms. */
    ConnectSchedule schedule_after_a_loss()
    {
        ConnectScheduleOptions options = limits();
        options.refusal_limit = milliseconds(1000);
        ConnectSchedule schedule(options, at(milliseconds(0)));
        schedule.on_connected(at(milliseconds(0)));
        static_cast<void>(schedule.on_lost(at(milliseconds(0))));
        return schedule;
    }
} // namespace

/** @brief Tests that wrong answers after a connection are retried until the refusal limit. */
TEST(Small_ConnectSchedule, WrongAnswersAfterAConnectionEndAtTheRefusalLimit)
{
    ConnectSchedule schedule = schedule_after_a_loss();

    EXPECT_EQ(schedule.on_refused(at(milliseconds(500))), milliseconds(200));
    EXPECT_EQ(schedule.on_refused(at(milliseconds(1499))), milliseconds(400));
    EXPECT_EQ(schedule.on_refused(at(milliseconds(1500))), std::nullopt);
}

/** @brief Tests that an attempt without an answer starts the refusal limit over. */
TEST(Small_ConnectSchedule, AFailureBetweenWrongAnswersStartsTheRefusalLimitOver)
{
    ConnectSchedule schedule = schedule_after_a_loss();
    ASSERT_TRUE(schedule.on_refused(at(milliseconds(500))).has_value());
    ASSERT_TRUE(schedule.on_failed(at(milliseconds(1000))).has_value());

    EXPECT_TRUE(schedule.on_refused(at(milliseconds(1500))).has_value());
}

/** @brief Tests that a connection starts the refusal limit over. */
TEST(Small_ConnectSchedule, AConnectionBetweenWrongAnswersStartsTheRefusalLimitOver)
{
    ConnectSchedule schedule = schedule_after_a_loss();
    ASSERT_TRUE(schedule.on_refused(at(milliseconds(500))).has_value());
    schedule.on_connected(at(milliseconds(1000)));
    ASSERT_TRUE(schedule.on_lost(at(milliseconds(1001))).has_value());

    EXPECT_TRUE(schedule.on_refused(at(milliseconds(1500))).has_value());
}
