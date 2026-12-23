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
 * @brief Tests the command line of the cluster_transfer benchmark's master.
 * @see tests/applications/benchmarks/cluster_transfer/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/api/data/residency.hpp>

#include "run_options.hpp"

using namespace ClusterTransfer;

/** @brief Tests that an empty command line measures three sizes, 15 samples after 3 warm-ups. */
TEST(Small_ClusterTransferOptions, NoOptionMeasuresTheDefaultSizesOnLoopback)
{
    const ParsedOptions parsed = parse_run_options({});

    ASSERT_TRUE(parsed.error.empty());
    EXPECT_EQ(parsed.options.listen.to_string(), "127.0.0.1:5555");
    EXPECT_EQ(parsed.options.mebibytes, (std::vector<std::size_t>{4, 64, 256}));
    EXPECT_EQ(parsed.options.samples, 15u);
    EXPECT_EQ(parsed.options.warm_ups, 3u);
    EXPECT_EQ(parsed.options.memory, SushiRuntime::Residency::Device);
}

/** @brief Tests that each option stores its value. */
TEST(Small_ClusterTransferOptions, EachOptionStoresItsValue)
{
    const ParsedOptions parsed = parse_run_options(
        {"--listen", "0.0.0.0:6000", "--secret-file", "key.bin", "--wait-s", "7", "--mib", "1,16",
         "--memory", "shared", "--samples", "5", "--warmup", "0", "--results", "out.txt"});

    ASSERT_TRUE(parsed.error.empty()) << parsed.error;
    EXPECT_EQ(parsed.options.listen.to_string(), "0.0.0.0:6000");
    EXPECT_EQ(parsed.options.secret_file, "key.bin");
    EXPECT_EQ(parsed.options.worker_wait.count(), 7);
    EXPECT_EQ(parsed.options.mebibytes, (std::vector<std::size_t>{1, 16}));
    EXPECT_EQ(parsed.options.memory, SushiRuntime::Residency::Shared);
    EXPECT_EQ(parsed.options.samples, 5u);
    EXPECT_EQ(parsed.options.warm_ups, 0u);
    EXPECT_EQ(parsed.options.results, "out.txt");
}

/** @brief Runs a test once per command line the benchmark refuses. */
class Small_ClusterTransferRefusal : public ::testing::TestWithParam<std::vector<std::string>>
{
};

/** @brief Tests that a refused command line names the option it was refused for. */
TEST_P(Small_ClusterTransferRefusal, ARefusedCommandLineNamesTheOption)
{
    const ParsedOptions parsed = parse_run_options(GetParam());

    EXPECT_NE(parsed.error.find(GetParam().front()), std::string::npos) << parsed.error;
}

INSTANTIATE_TEST_SUITE_P(
    CommandLines, Small_ClusterTransferRefusal,
    ::testing::Values(std::vector<std::string>{"--port", "5555"},
                      std::vector<std::string>{"--samples"},
                      std::vector<std::string>{"--samples", "0"},
                      std::vector<std::string>{"--samples", "3x"},
                      std::vector<std::string>{"--mib", "4,,64"},
                      std::vector<std::string>{"--mib", "4,"},
                      std::vector<std::string>{"--memory", "host"},
                      std::vector<std::string>{"--listen", "0.0.0.0"}));
