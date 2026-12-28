/**************************************************************************/
/* test_benchmark_driver.cpp                                              */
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
 * @file test_benchmark_driver.cpp
 * @brief Tests the exit code and the filters of run_benchmark().
 * @author Mustafa Garip
 */

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include "benchmark_driver.hpp"

using namespace GraphRuntimes;

namespace
{
    /** @brief Completes every sample and reports a fixed verdict on its output. */
    class FixedRunner final : public WorkloadRunner
    {
        public:
            /**
             * @brief Makes a runner whose output matches the oracle when @p verified and which
             *        times @p timed microseconds itself, or nothing.
             */
            FixedRunner(bool verified, std::optional<double> timed) noexcept
                : verified_(verified), timed_(timed)
            {

            }

            /** @brief Completes at once. */
            SampleStatus run_sample() override
            {
                return SampleStatus::Completed;
            }

            /** @brief Returns the time it was made with. */
            std::optional<double> timed_micros() const override
            {
                return timed_;
            }

            /** @brief Returns the verdict it was made with. */
            bool output_is_expected() override
            {
                return verified_;
            }

            /** @brief Names the path a fake takes. */
            std::string ran_path() const override
            {
                return "fake";
            }

            /** @brief States a recording of three lanes. */
            RecordingFacts recording() const override
            {
                RecordingFacts facts;
                facts.layout = "fixed-lanes";
                facts.lanes = 3;
                return facts;
            }

            /** @brief Records no failure. */
            std::string failure() const override
            {
                return {};
            }

        private:
            bool verified_;                /**< Whether the output matches. */
            std::optional<double> timed_;  /**< What it timed itself, or nothing. */
    };

    /** @brief Lists one chain row per path it is given and counts the runners made. */
    class FixedCatalog final : public CaseCatalog
    {
        public:
            /**
             * @brief Makes one row per entry of @p paths, verified as the entry says, whose
             *        runners time @p timed microseconds themselves, or nothing.
             */
            explicit FixedCatalog(std::vector<std::pair<std::string, bool>> paths,
                                  std::optional<double> timed = std::nullopt)
                : paths_(std::move(paths)), timed_(timed)
            {

            }

            /** @brief Returns one row per path; each counts the runners it makes. */
            std::vector<RunnerCase> cases(const RunOptions&) override
            {
                std::vector<RunnerCase> rows;
                for (const auto& [path, verified] : paths_)
                {
                    CaseLabel label;
                    label.runtime = "fake";
                    label.path = path;
                    label.variant = "none";
                    label.workload = {Workload::Chain, 1, 1};
                    rows.push_back({label, [this, verified = verified]
                    {
                        ++made_;
                        return std::make_unique<FixedRunner>(verified, timed_);
                    }});
                }
                return rows;
            }

            /** @brief Names a fake device. */
            std::string device() override
            {
                return "fake device";
            }

            /** @brief Names a fake version. */
            std::string runtime_version() const override
            {
                return "0";
            }

            /** @brief Names no SYCL runtime. */
            std::string sycl_runtime() const override
            {
                return "none";
            }

            /** @brief Returns how many runners the rows made. */
            std::size_t runners_made() const noexcept
            {
                return made_;
            }

        private:
            std::vector<std::pair<std::string, bool>> paths_; /**< Each row's path and verdict. */
            std::size_t made_ = 0;                            /**< Runners made so far. */
            std::optional<double> timed_;                     /**< What each runner times itself. */
    };

    /** @brief Returns the last line of the file at @p path. */
    std::string last_line(const std::string& path)
    {
        std::ifstream in(path);
        std::string last;
        for (std::string line; std::getline(in, line);)
            last = line;
        return last;
    }

    /** @brief Returns the options of one quick sample into a result file of its own. */
    std::vector<std::string> quick_run(const std::string& name)
    {
        const std::filesystem::path path =
            std::filesystem::path(::testing::TempDir()) / ("graph_runtimes_" + name + ".csv");
        std::filesystem::remove(path);
        return {"--samples", "1", "--warmup", "0", "--csv", path.string()};
    }
} // namespace

/** @brief Tests that a command line the parser refuses exits 2 and measures nothing. */
TEST(Small_BenchmarkDriver, ARefusedCommandLineExitsTwo)
{
    FixedCatalog catalog({{"graph", true}});

    EXPECT_EQ(run_benchmark("fake", {"--shape", "sideways"}, catalog), 2);
    EXPECT_EQ(catalog.runners_made(), 0u);
}

/** @brief Tests that a run whose every row matches its oracle exits 0. */
TEST(Medium_BenchmarkDriver, EveryVerifiedRowExitsZero)
{
    FixedCatalog catalog({{"stream", true}, {"graph", true}});

    EXPECT_EQ(run_benchmark("fake", quick_run("verified"), catalog), 0);
}

/** @brief Tests that one row whose output differs from its oracle makes the run exit 1. */
TEST(Medium_BenchmarkDriver, AnUnverifiedRowExitsOne)
{
    FixedCatalog catalog({{"stream", true}, {"graph", false}});

    EXPECT_EQ(run_benchmark("fake", quick_run("unverified"), catalog), 1);
}

/** @brief Tests that --path measures the rows of the path it names alone. */
TEST(Medium_BenchmarkDriver, APathFilterMeasuresThatPathAlone)
{
    FixedCatalog catalog({{"stream", false}, {"graph", true}});
    std::vector<std::string> arguments = quick_run("filtered");
    arguments.insert(arguments.end(), {"--path", "graph"});

    EXPECT_EQ(run_benchmark("fake", arguments, catalog), 0);
    EXPECT_EQ(catalog.runners_made(), 1u);
}

/** @brief Tests that --list-rows prints the rows' command lines and measures none of them. */
TEST(Small_BenchmarkDriver, ListingTheRowsMeasuresNone)
{
    FixedCatalog catalog({{"stream", true}, {"graph", true}});

    EXPECT_EQ(run_benchmark("fake", {"--list-rows"}, catalog), 0);
    EXPECT_EQ(catalog.runners_made(), 0u);
}

/** @brief Tests that a row carries what its runner said of the recording it replayed. */
TEST(Medium_BenchmarkDriver, ARowCarriesTheRecordingItsRunnerReplayed)
{
    FixedCatalog catalog({{"graph", true}});
    const std::vector<std::string> arguments = quick_run("recorded");

    ASSERT_EQ(run_benchmark("fake", arguments, catalog), 0);

    const std::string row = last_line(arguments.back());
    EXPECT_NE(row.find(",fixed-lanes,3,"), std::string::npos) << row;
}

/** @brief Tests that a runner which times its own part gives the row that time, not the clock's. */
TEST(Medium_BenchmarkDriver, ARunnerThatTimesItselfGivesTheRowItsOwnTime)
{
    FixedCatalog catalog({{"graph", true}}, 4000.0);
    const std::vector<std::string> arguments = quick_run("timed");

    ASSERT_EQ(run_benchmark("fake", arguments, catalog), 0);

    const std::string row = last_line(arguments.back());
    EXPECT_NE(row.find(",4000.0000,4000.0000,4000.0000,"), std::string::npos) << row;
}
