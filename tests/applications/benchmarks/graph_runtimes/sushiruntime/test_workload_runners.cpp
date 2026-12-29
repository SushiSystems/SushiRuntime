/**************************************************************************/
/* test_workload_runners.cpp                                              */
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
 * @file test_workload_runners.cpp
 * @brief Tests that every runner of SushiRuntime's side leaves its oracle on the CPU device.
 * @author Mustafa Garip
 */

#include <cstddef>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include "workload_runners.hpp"

using namespace GraphRuntimes;

namespace
{
    /** @brief Returns a row of @p workload at @p size, two steps a sample, on the CPU device. */
    RowSetup cpu_row(RuntimePath path, Workload workload, std::size_t size)
    {
        RowSetup setup;
        setup.path = path;
        setup.workload = {workload, size, 2};
        setup.device = SushiRuntime::DeviceKind::CPU;
        return setup;
    }

    /** @brief Runs two samples of @p runner and expects its output to match its oracle. */
    void expect_oracle(WorkloadRunner& runner)
    {
        ASSERT_EQ(runner.run_sample(), SampleStatus::Completed) << runner.failure();
        ASSERT_EQ(runner.run_sample(), SampleStatus::Completed) << runner.failure();
        EXPECT_TRUE(runner.output_is_expected()) << runner.failure();
    }
} // namespace

/** @brief Tests each stepped workload on the chain layer against its oracle. */
TEST(Medium_WorkloadRunners, EachSteppedWorkloadMatchesItsOracle)
{
    std::vector<std::unique_ptr<WorkloadRunner>> runners;
    runners.push_back(make_chain_runner(cpu_row(RuntimePath::Chain, Workload::Chain, 4)));
    runners.push_back(make_fan_out_runner(cpu_row(RuntimePath::Chain, Workload::FanOut, 4)));
    runners.push_back(make_wavefront_runner(cpu_row(RuntimePath::Chain, Workload::Wavefront, 2)));
    runners.push_back(make_pipeline_runner(cpu_row(RuntimePath::Chain, Workload::Pipeline, 1024)));

    for (const std::unique_ptr<WorkloadRunner>& runner : runners)
        expect_oracle(*runner);
}

/** @brief Tests the chain workload on the scheduler and on the replay against its oracle. */
TEST(Medium_WorkloadRunners, TheChainMatchesItsOracleOnTheOtherLayers)
{
    const std::unique_ptr<WorkloadRunner> scheduled =
        make_chain_runner(cpu_row(RuntimePath::Scheduler, Workload::Chain, 4));
    const std::unique_ptr<WorkloadRunner> replayed =
        make_chain_runner(cpu_row(RuntimePath::Replay, Workload::Chain, 4));

    expect_oracle(*scheduled);
    expect_oracle(*replayed);
}

/** @brief Tests the reuse, update and rebuild variants against the chain's oracle. */
TEST(Medium_WorkloadRunners, EachRebuildVariantMatchesItsOracle)
{
    const std::unique_ptr<WorkloadRunner> reused = make_rebuild_runner(
        cpu_row(RuntimePath::Chain, Workload::Rebuild, 4), RebuildVariant::Reuse);
    const std::unique_ptr<WorkloadRunner> updated = make_rebuild_runner(
        cpu_row(RuntimePath::Chain, Workload::Rebuild, 4), RebuildVariant::Update);
    const std::unique_ptr<WorkloadRunner> rebuilt = make_rebuild_runner(
        cpu_row(RuntimePath::Chain, Workload::Rebuild, 4), RebuildVariant::Rebuild);

    expect_oracle(*reused);
    expect_oracle(*updated);
    expect_oracle(*rebuilt);
}

/** @brief Tests that the record variant matches the chain's oracle and times its samples itself. */
TEST(Medium_WorkloadRunners, TheRecordVariantMatchesItsOracleAndTimesItself)
{
    const std::unique_ptr<WorkloadRunner> recorded =
        make_record_runner(cpu_row(RuntimePath::Replay, Workload::Rebuild, 4));

    expect_oracle(*recorded);
    EXPECT_TRUE(recorded->timed_micros().has_value());
}

/** @brief Tests that the handed variant matches the chain's oracle when its values change. */
TEST(Medium_WorkloadRunners, TheHandedVariantMatchesItsOracle)
{
    const std::unique_ptr<WorkloadRunner> handed =
        make_handed_runner(cpu_row(RuntimePath::Replay, Workload::Rebuild, 4));

    expect_oracle(*handed);
}
