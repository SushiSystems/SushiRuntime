/**************************************************************************/
/* test_run_options.cpp                                                   */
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
 * @file test_run_options.cpp
 * @brief Tests the command line every program of the comparison reads.
 * @author Mustafa Garip
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "run_options.hpp"

using namespace GraphRuntimes;

/** @brief Tests that an empty command line runs every workload, 15 samples after 3 warm-ups. */
TEST(Small_RunOptions, NoOptionRunsEveryWorkload)
{
    const ParsedOptions parsed = parse_run_options({});

    ASSERT_TRUE(parsed.error.empty());
    EXPECT_EQ(parsed.options.workloads, every_workload());
    EXPECT_EQ(parsed.options.samples, 15u);
    EXPECT_EQ(parsed.options.warmups, 30u);
    EXPECT_EQ(parsed.options.layout, "raced");
    EXPECT_EQ(parsed.options.launch_nodes, 16u);
}

/** @brief Tests that --workload keeps the one workload it names. */
TEST(Small_RunOptions, AWorkloadOptionKeepsThatWorkloadAlone)
{
    const ParsedOptions parsed = parse_run_options({"--workload", "pipeline"});

    EXPECT_EQ(parsed.options.workloads, std::vector<Workload>{Workload::Pipeline});
}

/** @brief Tests that a refused command line says why. */
TEST(Small_RunOptions, ARefusedCommandLineSaysWhy)
{
    EXPECT_FALSE(parse_run_options({"--workload", "fanout"}).error.empty());
    EXPECT_FALSE(parse_run_options({"--samples", "0"}).error.empty());
    EXPECT_FALSE(parse_run_options({"--memory", "host"}).error.empty());
    EXPECT_FALSE(parse_run_options({"--size"}).error.empty());
    EXPECT_FALSE(parse_run_options({"--layout", "lanes_0"}).error.empty());
    EXPECT_FALSE(parse_run_options({"--launch-nodes", "0"}).error.empty());
}

/** @brief Tests that no warm-up at all is a count the command line accepts. */
TEST(Small_RunOptions, ZeroWarmUpsAreAccepted)
{
    const ParsedOptions parsed = parse_run_options({"--warmup", "0"});

    ASSERT_TRUE(parsed.error.empty());
    EXPECT_EQ(parsed.options.warmups, 0u);
}

/** @brief Tests that --size replaces the default sizes and keeps the first one's steps. */
TEST(Small_RunOptions, ASizeReplacesTheDefaultSizes)
{
    RunOptions options;
    options.size = 32;

    const std::vector<WorkloadShape> shapes = shapes_to_run(options, Workload::Chain);

    ASSERT_EQ(shapes.size(), 1u);
    EXPECT_EQ(shapes[0].size, 32u);
    EXPECT_EQ(shapes[0].steps, 100u);
}

/** @brief Tests that --steps replaces the steps of every default size. */
TEST(Small_RunOptions, StepsReplaceTheStepsOfEverySize)
{
    RunOptions options;
    options.steps = 7;

    const std::vector<WorkloadShape> shapes = shapes_to_run(options, Workload::FanOut);

    ASSERT_EQ(shapes.size(), 3u);
    EXPECT_EQ(shapes[0].steps, 7u);
    EXPECT_EQ(shapes[2].steps, 7u);
}

/** @brief Tests that --variant keeps the variant it names. */
TEST(Small_RunOptions, AVariantOptionKeepsThatVariant)
{
    const ParsedOptions parsed = parse_run_options({"--variant", "reuse"});

    ASSERT_TRUE(parsed.error.empty());
    EXPECT_EQ(parsed.options.variant, "reuse");
}

/** @brief Tests that all selects every value and a name selects itself alone. */
TEST(Small_RunOptions, AFilterSelectsItsNameOrEverything)
{
    EXPECT_TRUE(selects("all", "replay"));
    EXPECT_TRUE(selects("replay", "replay"));
    EXPECT_FALSE(selects("chain", "replay"));
}
