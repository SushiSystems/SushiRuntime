/**************************************************************************/
/* test_cancel_signal.cpp                                                 */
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
 * @file test_cancel_signal.cpp
 * @brief Tests that a CancelSignal starts clear, holds a cancel and drops it on clear().
 * @see tests/foundation/core/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/core/cancel_signal.hpp>

using SushiRuntime::Detail::CancelSignal;

/** @brief Tests that a new signal reports no cancellation. */
TEST(Small_CancelSignal, ANewSignalIsNotCancelled)
{
    const CancelSignal signal;

    EXPECT_FALSE(signal.is_cancelled());
}

/** @brief Tests that a cancel holds through repeated reads. */
TEST(Small_CancelSignal, ACancelHoldsUntilCleared)
{
    CancelSignal signal;

    signal.cancel();

    EXPECT_TRUE(signal.is_cancelled());
    EXPECT_TRUE(signal.is_cancelled());
}

/** @brief Tests that clear() drops a cancel, so the next run starts clean. */
TEST(Small_CancelSignal, ClearDropsTheCancel)
{
    CancelSignal signal;
    signal.cancel();

    signal.clear();

    EXPECT_FALSE(signal.is_cancelled());
}
