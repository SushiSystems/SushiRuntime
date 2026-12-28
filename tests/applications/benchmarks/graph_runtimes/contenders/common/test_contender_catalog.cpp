/**************************************************************************/
/* test_contender_catalog.cpp                                             */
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
 * @file test_contender_catalog.cpp
 * @brief Tests the rows a contender measures and the factory each row builds its runner with.
 * @author Mustafa Garip
 */

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "contender_catalog.hpp"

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

    /** @brief Returns a factory that keeps the last row it was asked for in @p seen. */
    ContenderFactory recording(ContenderRow& seen)
    {
        return [&seen](const ContenderRow& row)
        {
            seen = row;
            return std::make_unique<IdleRunner>();
        };
    }

    /** @brief Returns options that run @p workload at size 16 alone. */
    RunOptions one_size_of(Workload workload)
    {
        RunOptions options;
        options.workloads = {workload};
        options.size = 16;
        return options;
    }
} // namespace

/** @brief Tests that a stream path with no rebuild variant gives the graph path's row alone. */
TEST(Small_ContenderCatalog, AStreamPathHasNoRebuildRow)
{
    ContenderRow seen;
    ContenderCatalog catalog("fake", "0",
                             {{"stream", recording(seen), {}},
                              {"graph", recording(seen),
                               {{RebuildVariant::Rebuild, recording(seen)}}}},
                             [] { return std::string("device"); });

    const std::vector<RunnerCase> rows = catalog.cases(one_size_of(Workload::Rebuild));

    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].label.path, "graph");
    EXPECT_EQ(rows[0].label.variant, "rebuild");
}

/** @brief Tests that a row's runner comes from its path's factory, given the row's shape. */
TEST(Small_ContenderCatalog, ARowBuildsItsRunnerWithItsShape)
{
    ContenderRow stream;
    ContenderRow graph;
    ContenderCatalog catalog("fake", "0", {{"stream", recording(stream), {}},
                                           {"graph", recording(graph), {}}},
                             [] { return std::string("device"); });
    const std::vector<RunnerCase> rows = catalog.cases(one_size_of(Workload::Chain));
    ASSERT_EQ(rows.size(), 4u);

    static_cast<void>(rows[3].make());

    EXPECT_EQ(rows[3].label.path, "graph");
    EXPECT_EQ(graph.shape, CallShape::Each);
    EXPECT_EQ(graph.workload.size, 16u);
}

/** @brief Tests that the device a contender reports is what its reader names. */
TEST(Small_ContenderCatalog, TheDeviceIsWhatItsReaderNames)
{
    ContenderCatalog catalog("fake", "0", {}, [] { return std::string("GPU driver 1.0"); });

    EXPECT_EQ(catalog.device(), "GPU driver 1.0");
}
