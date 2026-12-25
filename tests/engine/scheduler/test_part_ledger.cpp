/**************************************************************************/
/* test_part_ledger.cpp                                                   */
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
 * @file test_part_ledger.cpp
 * @brief Tests PartLedger: take() returns the records in order and keeps none.
 * @see tests/engine/scheduler/README.md
 * @author Mustafa Garip
 */

#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/scheduler/part_ledger.hpp>
#include <SushiRuntime/task/part_record.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Scheduler;
using SushiRuntime::Internal::Graph::PartRecord;

/** @brief Tests that take() returns the records in the order they came and a second take() returns none. */
TEST(Small_PartLedger, TakeReturnsTheRecordsInOrderAndKeepsNone)
{
    PartLedger ledger;
    PartRecord first;
    first.device_index = 0;
    first.operations = 10;
    PartRecord second;
    second.device_index = 1;
    second.operations = 20;
    ledger.record(first);
    ledger.record(second);

    const std::vector<PartRecord> taken = ledger.take();

    ASSERT_EQ(taken.size(), 2U);
    EXPECT_EQ(taken[0].operations, 10U);
    EXPECT_EQ(taken[1].device_index, 1U);
    EXPECT_TRUE(ledger.take().empty());
}
