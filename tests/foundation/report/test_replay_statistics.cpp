/**************************************************************************/
/* test_replay_statistics.cpp                                             */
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
 * @file test_replay_statistics.cpp
 * @brief Tests the names of the layouts a recording is reported under.
 * @see tests/foundation/report/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/report/replay_statistics.hpp>

using namespace SushiRuntime;

/** @brief Tests that each layout has the name a log line and a CSV column carry. */
TEST(Small_ReplayStatistics, EachLayoutHasItsName)
{
    EXPECT_STREQ(name_of(RecordedLayout::None), "none");
    EXPECT_STREQ(name_of(RecordedLayout::OneLane), "one-lane");
    EXPECT_STREQ(name_of(RecordedLayout::CostedLanes), "costed");
    EXPECT_STREQ(name_of(RecordedLayout::FixedLanes), "fixed-lanes");
    EXPECT_STREQ(name_of(RecordedLayout::EveryEdge), "every-edge");
    EXPECT_STREQ(name_of(RecordedLayout::InOrderQueue), "in-order-queue");
}
