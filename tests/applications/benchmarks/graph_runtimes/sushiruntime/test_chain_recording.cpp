/**************************************************************************/
/* test_chain_recording.cpp                                               */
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
 * @file test_chain_recording.cpp
 * @brief Tests that the recorded chain carries a count through every node.
 * @author Mustafa Garip
 */

#include <cstdint>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include "chain_recording.hpp"
#include "graph_session.hpp"

using namespace GraphRuntimes;

/** @brief Tests that one step of a chain of four leaves four in the last counter. */
TEST(Medium_ChainRecording, OneStepOfFourNodesEndsAtFour)
{
    GraphSession session(RuntimePath::Chain, MemoryKind::Device, SushiRuntime::DeviceKind::CPU);
    const std::optional<SushiRuntime::Buffer<std::int32_t>> values =
        session.filled_buffer(std::vector<std::int32_t>(5, 0));
    ASSERT_TRUE(values.has_value()) << session.failure();
    record_chain(session.graph(), *values, 4, 1);

    ASSERT_EQ(session.run(CallShape::Steps, 1), SampleStatus::Completed) << session.failure();
    const std::optional<std::vector<std::int32_t>> tail = session.read_back(*values, {4, 1});

    ASSERT_TRUE(tail.has_value()) << session.failure();
    EXPECT_EQ(tail->front(), 4);
}

/** @brief Tests that a handed chain adds the values the host gave, one a kernel. */
TEST(Medium_ChainRecording, OneStepOfAHandedChainAddsEveryGivenValue)
{
    GraphSession session(RuntimePath::Chain, MemoryKind::Device, SushiRuntime::DeviceKind::CPU);
    const std::optional<SushiRuntime::Buffer<std::int32_t>> values =
        session.filled_buffer(std::vector<std::int32_t>(5, 0));
    const std::optional<SushiRuntime::Buffer<std::int32_t>> given = session.filled_buffer_in(
        SushiRuntime::Residency::Host, std::vector<std::int32_t>{1, 20, 300, 4000});
    const std::optional<SushiRuntime::Buffer<std::int32_t>> handed =
        session.filled_buffer(std::vector<std::int32_t>(4, 0));
    ASSERT_TRUE(values && given && handed) << session.failure();
    record_handed_chain(session.graph(), *values, *given, *handed, 4);

    ASSERT_EQ(session.run(CallShape::Steps, 1), SampleStatus::Completed) << session.failure();
    const std::optional<std::vector<std::int32_t>> after = session.read_back(*values, {0, 5});

    ASSERT_TRUE(after.has_value()) << session.failure();
    EXPECT_EQ(*after, (std::vector<std::int32_t>{0, 1, 21, 321, 4321}));
}
