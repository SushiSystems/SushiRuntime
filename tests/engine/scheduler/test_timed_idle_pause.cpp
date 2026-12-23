/**************************************************************************/
/* test_timed_idle_pause.cpp                                              */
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
 * @file test_timed_idle_pause.cpp
 * @brief Tests TimedIdlePause against the pause contract and its own time.
 * @see tests/engine/scheduler/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <memory>

#include <gtest/gtest.h>

#include <SushiRuntime/scheduler/timed_idle_pause.hpp>

#include "support/idle_pause_contract.hpp"

using SushiRuntime::Internal::Scheduler::IdlePause;
using SushiRuntime::Internal::Scheduler::TimedIdlePause;

namespace
{
    /** @brief Makes a pause of one hour, so a case that ends was woken. */
    struct TimedPauseMaker
    {
        /** @brief Returns the adapter under test. */
        static std::unique_ptr<IdlePause> make()
        {
            return std::make_unique<TimedIdlePause>(std::chrono::hours(1));
        }
    };
} // namespace

namespace TestSupport
{
    /** @brief Runs the IdlePause contract on the timed adapter. */
    INSTANTIATE_TYPED_TEST_SUITE_P(Medium_TimedIdlePause, IdlePauseContract, ::TimedPauseMaker, );
} // namespace TestSupport

/** @brief Tests that a pause nobody ends is over after its time. */
TEST(Medium_TimedIdlePause, APauseNobodyEndsIsOverAfterItsTime)
{
    TimedIdlePause pause(std::chrono::milliseconds(1));

    const TestSupport::PausedWorker worker(pause);

    EXPECT_TRUE(worker.left());
}
