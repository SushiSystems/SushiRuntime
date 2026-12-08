/**************************************************************************/
/* test_time_objective.cpp                                                */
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
 * @file test_time_objective.cpp
 * @brief Tests TimeObjective, which takes a cut that shortens the step.
 * @see tests/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/partitioning/time_objective.hpp>

using namespace SushiRuntime::Internal::Coherence;

namespace
{
    /** @brief Tests that Time prices a plan by its step and takes only a cut whose step is shorter. */
    TEST(Small_TimeObjective, TakesOnlyAShorterStep)
    {
        const TimeObjective time;
        const SplitOutcome whole{1.0, {ExecutorBusy{1.0, 200.0}}};

        EXPECT_DOUBLE_EQ(time.cost_of(whole), 1.0);
        EXPECT_TRUE(time.is_accepted(whole, SplitOutcome{0.6, {}}));
        EXPECT_FALSE(time.is_accepted(whole, SplitOutcome{1.0, {}}));
    }
} // namespace
