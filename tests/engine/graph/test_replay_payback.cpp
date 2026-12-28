/**************************************************************************/
/* test_replay_payback.cpp                                                */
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
 * @file test_replay_payback.cpp
 * @brief Tests ReplayPayback, which tells when recording a plan costs more than replaying saves.
 * @see tests/engine/graph/README.md
 * @author Mustafa Garip
 */

#include <cstddef>

#include <gtest/gtest.h>

#include <SushiRuntime/graph/replay_payback.hpp>

namespace
{
    using SushiRuntime::Internal::Graph::ReplayPayback;

    /** @brief What one replayed step saves in these tests. */
    constexpr double K_SAVED_STEP_NS = 100.0;

    /**
     * @brief Closes an account of one recording of 1000 ns and @p steps steps, and returns its
     *        answer.
     */
    bool close_after(ReplayPayback& payback, std::size_t steps)
    {
        payback.add_recording(1000);
        payback.add_steps(steps);
        return payback.close(K_SAVED_STEP_NS);
    }
} // namespace

/** @brief Tests that the last of K_UNPAID_ACCOUNTS unpaid accounts in a row stops the plan. */
TEST(Small_ReplayPayback, UnpaidAccountsInARowStopThePlan)
{
    ReplayPayback payback;
    for (std::size_t account = 1; account < ReplayPayback::K_UNPAID_ACCOUNTS; ++account)
        EXPECT_FALSE(close_after(payback, 1)) << "account " << account;

    EXPECT_TRUE(close_after(payback, 1));
}

/** @brief Tests that an account whose steps save what its recording cost is paid. */
TEST(Small_ReplayPayback, AnAccountThatSavesWhatItCostIsPaid)
{
    ReplayPayback payback;
    for (std::size_t account = 0; account < ReplayPayback::K_UNPAID_ACCOUNTS; ++account)
        EXPECT_FALSE(close_after(payback, 10)) << "account " << account;
}

/** @brief Tests that a paid account ends the row of unpaid ones. */
TEST(Small_ReplayPayback, APaidAccountStartsTheCountAgain)
{
    ReplayPayback payback;
    for (std::size_t account = 1; account < ReplayPayback::K_UNPAID_ACCOUNTS; ++account)
        static_cast<void>(close_after(payback, 1));
    static_cast<void>(close_after(payback, 10));

    EXPECT_FALSE(close_after(payback, 1));
}

/** @brief Tests that closing starts an account of nothing, which the steps before it do not pay. */
TEST(Small_ReplayPayback, AClosedAccountLeavesNoStepsToTheNext)
{
    ReplayPayback payback;
    static_cast<void>(close_after(payback, 1000));
    for (std::size_t account = 1; account < ReplayPayback::K_UNPAID_ACCOUNTS; ++account)
        static_cast<void>(close_after(payback, 1));

    EXPECT_TRUE(close_after(payback, 1));
}
