/**************************************************************************/
/* test_workload_runner.cpp                                               */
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
 * @file test_workload_runner.cpp
 * @brief Tests that a runner owned through its interface is destroyed whole.
 * @author Mustafa Garip
 */

#include <memory>
#include <optional>
#include <string>

#include <gtest/gtest.h>

#include "workload_runner.hpp"

using namespace GraphRuntimes;

namespace
{
    /** @brief Sets a flag when it is destroyed. */
    class CountedRunner final : public WorkloadRunner
    {
        public:
            /** @brief Makes a runner that sets @p destroyed when it goes. */
            explicit CountedRunner(bool& destroyed) noexcept : destroyed_(destroyed)
            {

            }

            /** @brief Sets the flag it was given. */
            ~CountedRunner() override
            {
                destroyed_ = true;
            }

            CountedRunner(const CountedRunner&) = delete;
            CountedRunner& operator=(const CountedRunner&) = delete;
            CountedRunner(CountedRunner&&) = delete;
            CountedRunner& operator=(CountedRunner&&) = delete;

            /** @brief Completes at once. */
            SampleStatus run_sample() override
            {
                return SampleStatus::Completed;
            }

            /** @brief Times nothing itself. */
            std::optional<double> timed_micros() const override
            {
                return std::nullopt;
            }

            /** @brief Matches. */
            bool output_is_expected() override
            {
                return true;
            }

            /** @brief Names no path. */
            std::string ran_path() const override
            {
                return {};
            }

            /** @brief Replays no recording. */
            RecordingFacts recording() const override
            {
                return {};
            }

            /** @brief Records no failure. */
            std::string failure() const override
            {
                return {};
            }

        private:
            bool& destroyed_; /**< The flag set on destruction. */
    };
} // namespace

/** @brief Tests that the driver, holding a runner through its interface, destroys it whole. */
TEST(Small_WorkloadRunner, ARunnerOwnedThroughItsInterfaceIsDestroyedWhole)
{
    bool destroyed = false;
    std::unique_ptr<WorkloadRunner> runner = std::make_unique<CountedRunner>(destroyed);

    runner.reset();

    EXPECT_TRUE(destroyed);
}
