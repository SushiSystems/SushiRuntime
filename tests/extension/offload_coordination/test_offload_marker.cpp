/**************************************************************************/
/* test_offload_marker.cpp                                                */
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
 * @file test_offload_marker.cpp
 * @brief Tests OffloadMarker: which nodes may leave, and the one WARN about those that stay.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <memory>
#include <string>

#include <gtest/gtest.h>

#include <SushiLog/log/log_level.hpp>

#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/task/placed_split.hpp>
#include <SushiRuntime/task/task_types.hpp>
#include <SushiRuntime/test_runner/log_capture.hpp>

#include "offload_rig.hpp"

namespace OffloadTests
{
    /** @brief Marks nodes over two shared buffers and one that is not. */
    class Small_OffloadMarker : public OffloadRig
    {
    };

    /** @brief Tests that a pass that leaves op-tagged nodes here logs one WARN with counts. */
    TEST_F(Small_OffloadMarker, OnePassWarnsOnceForTheNodesThatStay)
    {
        const TestRunner::LogCapture log;
        const sushi_ptr<Node> offloadable =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        const sushi_ptr<Node> without_worker =
            fixed_node(K_ABSENT_OPERATION, first_.data(), second_.data());
        const sushi_ptr<Node> without_share =
            fixed_node(K_KNOWN_OPERATION, first_.data(), unshared_.data());
        const sushi_ptr<Node> untagged =
            fixed_node(OperationID(0), first_.data(), unshared_.data());

        mark({offloadable, without_worker, without_share, untagged, sushi_ptr<Node>()});

        EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 1u);
        EXPECT_TRUE(log.has_message(
            SushiLog::LogLevel::Warn,
            "2 of 3 op-tagged nodes will run locally: 1 no live worker for the op, 1 buffer not "
            "shared, 0 buffer written twice, 0 buffer written in part (first: op " +
                std::to_string(K_ABSENT_OPERATION.value) + ")"));
        EXPECT_TRUE(offloadable->offload_state()->offloadable);
        EXPECT_FALSE(without_worker->offload_state()->offloadable);
        EXPECT_EQ(without_share->offload_state(), nullptr);
        EXPECT_EQ(untagged->offload_state(), nullptr);
    }

    /** @brief Tests that a pass whose op-tagged nodes may all leave logs nothing. */
    TEST_F(Small_OffloadMarker, APassWithNothingLeftHereLogsNothing)
    {
        const TestRunner::LogCapture log;

        mark({fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data())});

        EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 0u);
    }

    /** @brief Tests that an untagged node keeps a state only when it writes a shared buffer. */
    TEST_F(Small_OffloadMarker, AnUntaggedNodeKeepsAStateOnlyForAWriteThatIsShared)
    {
        const sushi_ptr<Node> writer =
            fixed_node(OperationID(0), unshared_.data(), second_.data());
        const sushi_ptr<Node> reader =
            fixed_node(OperationID(0), second_.data(), unshared_.data());

        mark({writer, reader});

        EXPECT_EQ(reader->offload_state(), nullptr);
        ASSERT_NE(writer->offload_state(), nullptr);
        EXPECT_FALSE(writer->offload_state()->offloadable);
    }

    /** @brief Tests that a node whose writes name one buffer twice stays here and is counted. */
    TEST_F(Small_OffloadMarker, ANodeThatWritesOneBufferTwiceStays)
    {
        const TestRunner::LogCapture log;
        const sushi_ptr<Node> fixed =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        fixed->io_writes_.emplace_back(handles_.place(second_.data()));
        const sushi_ptr<Node> dynamic =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        dynamic->offload().live_reads = live_list(1, first_.data());
        dynamic->offload().live_writes = live_list(2, second_.data());

        mark({fixed, dynamic});

        EXPECT_FALSE(fixed->offload_state()->offloadable);
        EXPECT_FALSE(dynamic->offload_state()->offloadable);
        EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 1u);
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Warn, "2 buffer written twice"));
    }

    /** @brief Tests that one buffer as an input and as an output is one write, so it may leave. */
    TEST_F(Small_OffloadMarker, ANodeThatUpdatesABufferInPlaceMayLeave)
    {
        const sushi_ptr<Node> in_place =
            fixed_node(K_KNOWN_OPERATION, second_.data(), second_.data());

        mark({in_place});

        EXPECT_TRUE(in_place->offload_state()->offloadable);
    }

    /** @brief Tests that a node that writes a window of a shared buffer stays here. */
    TEST_F(Small_OffloadMarker, Regression_ANodeThatWritesPartOfABufferStays)
    {
        const TestRunner::LogCapture log;
        const sushi_ptr<Node> head =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        head->io_writes_ = {BufferRegion(handles_.place(second_.data()), 0, sizeof(float))};
        const sushi_ptr<Node> tail =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        tail->io_writes_ = {
            BufferRegion(handles_.place(second_.data()), sizeof(float), BufferRegion::K_WHOLE)};

        mark({head, tail});

        EXPECT_FALSE(head->offload_state()->offloadable);
        EXPECT_FALSE(tail->offload_state()->offloadable);
        EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 1u);
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Warn, "2 buffer written in part"));
    }

    /** @brief Tests that a window that covers the whole buffer keeps no node here. */
    TEST_F(Small_OffloadMarker, ANodeThatNamesEveryByteOfItsBufferMayLeave)
    {
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        node->io_writes_ = {BufferRegion(handles_.place(second_.data()), 0, sizeof(Storage))};

        mark({node});

        EXPECT_TRUE(node->offload_state()->offloadable);
    }

    /** @brief Tests that a node the plan cut into parts does not also leave as one task. */
    TEST_F(Small_OffloadMarker, Regression_ANodeWhosePartsArePlacedStaysWithoutAWarning)
    {
        const TestRunner::LogCapture log;
        const sushi_ptr<Node> fixed =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        fixed->placed_split = std::make_shared<Internal::Graph::PlacedSplit>();
        const sushi_ptr<Node> dynamic =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        dynamic->placed_split = fixed->placed_split;
        dynamic->offload().live_reads = live_list(1, first_.data());
        dynamic->offload().live_writes = live_list(1, second_.data());

        mark({fixed, dynamic});

        EXPECT_FALSE(fixed->offload_state()->offloadable);
        EXPECT_FALSE(dynamic->offload_state()->offloadable);
        EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 0u);
    }
} // namespace OffloadTests
