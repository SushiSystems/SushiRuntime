/**************************************************************************/
/* test_runner_case.cpp                                                   */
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
 * @file test_runner_case.cpp
 * @brief Tests that a row's case builds a fresh runner each time it is asked.
 * @author Mustafa Garip
 */

#include <memory>
#include <optional>
#include <string>

#include <gtest/gtest.h>

#include "runner_case.hpp"

using namespace GraphRuntimes;

namespace
{
    /** @brief Completes every sample and matches every oracle. */
    class IdleRunner final : public WorkloadRunner
    {
        public:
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
    };
} // namespace

/** @brief Tests that each call of make() builds a runner of its own. */
TEST(Small_RunnerCase, EachCallBuildsARunnerOfItsOwn)
{
    int made = 0;
    const RunnerCase row{CaseLabel{}, [&made]
    {
        ++made;
        return std::make_unique<IdleRunner>();
    }};

    const std::unique_ptr<WorkloadRunner> first = row.make();
    const std::unique_ptr<WorkloadRunner> second = row.make();

    EXPECT_EQ(made, 2);
    EXPECT_NE(first.get(), second.get());
}
