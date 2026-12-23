/**************************************************************************/
/* test_manual_idle_pause.cpp                                             */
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
 * @file test_manual_idle_pause.cpp
 * @brief Tests ManualIdlePause against the pause contract and its counts.
 * @see tests/engine/scheduler/README.md
 * @author Mustafa Garip
 */

#include <memory>

#include <gtest/gtest.h>

#include <SushiRuntime/scheduler/manual_idle_pause.hpp>

#include "support/idle_pause_contract.hpp"

using SushiRuntime::Internal::Scheduler::IdlePause;
using SushiRuntime::Internal::Scheduler::ManualIdlePause;

namespace
{
    /** @brief Makes the adapter the contract runs on. */
    struct ManualPauseMaker
    {
        /** @brief Returns the adapter under test. */
        static std::unique_ptr<IdlePause> make() { return std::make_unique<ManualIdlePause>(); }
    };
} // namespace

namespace TestSupport
{
    /** @brief Runs the IdlePause contract on the manual adapter. */
    INSTANTIATE_TYPED_TEST_SUITE_P(Medium_ManualIdlePause, IdlePauseContract, ::ManualPauseMaker, );
} // namespace TestSupport

/** @brief Tests that the wait for a pause returns while the worker is still in it. */
TEST(Medium_ManualIdlePause, WaitForPausesReturnsDuringThePause)
{
    ManualIdlePause pause;
    const TestSupport::PausedWorker worker(pause);

    pause.wait_for_pauses(1);

    EXPECT_EQ(pause.wakes(), 0u);
}

/** @brief Tests that every wake is counted, one that finds no worker included. */
TEST(Small_ManualIdlePause, CountsEveryWake)
{
    ManualIdlePause pause;

    pause.wake_one();
    pause.wake_all();

    EXPECT_EQ(pause.wakes(), 2u);
}
