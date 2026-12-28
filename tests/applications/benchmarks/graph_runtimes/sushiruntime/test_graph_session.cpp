/**************************************************************************/
/* test_graph_session.cpp                                                 */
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
 * @file test_graph_session.cpp
 * @brief Tests GraphSession on the CPU device: its buffers and its first failure.
 * @author Mustafa Garip
 */

#include <cstdint>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include "chain_recording.hpp"
#include "graph_session.hpp"

using namespace GraphRuntimes;

/** @brief Tests that a buffer filled from the host reads back the values it was filled with. */
TEST(Medium_GraphSession, AFilledBufferReadsBackItsValues)
{
    GraphSession session(RuntimePath::Chain, MemoryKind::Device, SushiRuntime::DeviceKind::CPU);
    ASSERT_TRUE(session.is_ready()) << session.failure();

    const std::optional<SushiRuntime::Buffer<std::int32_t>> buffer =
        session.filled_buffer<std::int32_t>({4, 5, 6});
    ASSERT_TRUE(buffer.has_value()) << session.failure();
    const std::optional<std::vector<std::int32_t>> read = session.read_back(*buffer, {0, 3});

    ASSERT_TRUE(read.has_value()) << session.failure();
    EXPECT_EQ(*read, (std::vector<std::int32_t>{4, 5, 6}));
}

/** @brief Tests that a run on the chain states no recording. */
TEST(Medium_GraphSession, AChainedRunStatesNoRecording)
{
    GraphSession session(RuntimePath::Chain, MemoryKind::Device, SushiRuntime::DeviceKind::CPU);
    const std::optional<SushiRuntime::Buffer<std::int32_t>> values =
        session.filled_buffer(std::vector<std::int32_t>(3, 0));
    ASSERT_TRUE(values.has_value()) << session.failure();
    record_chain(session.graph(), *values, 2, 1);

    ASSERT_EQ(session.run(CallShape::Steps, 2), SampleStatus::Completed) << session.failure();

    EXPECT_EQ(session.recording().layout, "none");
    EXPECT_EQ(session.recording().launch_steps, 0u);
}

/** @brief Tests that a session keeps the first failure recorded and is no longer ready. */
TEST(Medium_GraphSession, TheFirstFailureIsKept)
{
    GraphSession session(RuntimePath::Chain, MemoryKind::Shared, SushiRuntime::DeviceKind::CPU);
    ASSERT_TRUE(session.is_ready()) << session.failure();

    session.fail("first");
    session.fail("second");

    EXPECT_EQ(session.failure(), "first");
    EXPECT_FALSE(session.is_ready());
}
