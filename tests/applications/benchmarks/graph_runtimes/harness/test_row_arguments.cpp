/**************************************************************************/
/* test_row_arguments.cpp                                                 */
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
 * @file test_row_arguments.cpp
 * @brief Tests that a row's command line selects that row when the options parser reads it.
 * @author Mustafa Garip
 */

#include <cstddef>
#include <optional>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "row_arguments.hpp"
#include "run_options.hpp"

using namespace GraphRuntimes;

namespace
{
    /** @brief Returns the words of @p line, split at single spaces. */
    std::vector<std::string> words_of(const std::string& line)
    {
        std::istringstream in(line);
        std::vector<std::string> words;
        for (std::string word; in >> word;)
            words.push_back(word);
        return words;
    }
} // namespace

/** @brief Tests that the line of a reuse row parses back to that row's every filter and count. */
TEST(Small_RowArguments, TheLineParsesBackToItsRow)
{
    CaseLabel label;
    label.path = "replay";
    label.variant = "reuse";
    label.shape = CallShape::Each;
    label.memory = MemoryKind::Shared;
    label.workload = {Workload::Rebuild, 256, 40};

    const ParsedOptions parsed = parse_run_options(words_of(row_arguments(label, 7, 0)));

    ASSERT_TRUE(parsed.error.empty());
    EXPECT_EQ(parsed.options.workloads, std::vector<Workload>{Workload::Rebuild});
    EXPECT_EQ(parsed.options.size, std::optional<std::size_t>(256));
    EXPECT_EQ(parsed.options.steps, std::optional<std::size_t>(40));
    EXPECT_EQ(parsed.options.path, "replay");
    EXPECT_EQ(parsed.options.shape, "each");
    EXPECT_EQ(parsed.options.variant, "reuse");
    EXPECT_EQ(parsed.options.memory, MemoryKind::Shared);
    EXPECT_EQ(parsed.options.samples, 7u);
    EXPECT_EQ(parsed.options.warmups, 0u);
}

/** @brief Tests that the line of a replay row parses back to its layout and its launch nodes. */
TEST(Small_RowArguments, AReplayLineParsesBackToItsRecording)
{
    CaseLabel label;
    label.path = "replay";
    label.variant = "none";
    label.workload = {Workload::Wavefront, 16, 10};
    label.replay = ReplayChoice{{ReplayLayoutKind::Lanes, 6}, 32};

    const ParsedOptions parsed = parse_run_options(words_of(row_arguments(label, 7, 0)));

    ASSERT_TRUE(parsed.error.empty());
    EXPECT_EQ(parsed.options.layout, "lanes_6");
    EXPECT_EQ(parsed.options.launch_nodes, 32u);
}
