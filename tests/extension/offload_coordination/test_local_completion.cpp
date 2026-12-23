/**************************************************************************/
/* test_local_completion.cpp                                              */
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
 * @file test_local_completion.cpp
 * @brief Tests LocalCompletion: the versions and producers of what a node wrote on the master.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <memory>
#include <optional>

#include <gtest/gtest.h>

#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/task/placed_split.hpp>
#include <SushiRuntime/task/task_types.hpp>

#include "offload_rig.hpp"

namespace OffloadTests
{
    /** @brief Ends nodes that ran on the master. */
    class Small_LocalCompletion : public OffloadRig
    {
    };

    /** @brief Tests that a node raises only the shared buffers it writes. */
    TEST_F(Small_LocalCompletion, ANodeRaisesOnlyItsSharedWrites)
    {
        const sushi_ptr<Node> writer =
            fixed_node(OperationID(0), first_.data(), second_.data());
        const sushi_ptr<Node> reader =
            fixed_node(OperationID(0), second_.data(), unshared_.data());
        mark({writer, reader});
        const std::uint32_t first_version = version_of(first_.data());
        const std::uint32_t second_version = version_of(second_.data());

        local_.complete(*writer);
        local_.complete(*reader);

        EXPECT_EQ(version_of(first_.data()), first_version);
        EXPECT_EQ(version_of(second_.data()), second_version + 1);
    }

    /** @brief Tests that the node is the producer of the version it raised, held by the master. */
    TEST_F(Small_LocalCompletion, TheNodeIsTheProducerOfTheVersionItWrote)
    {
        const sushi_ptr<Node> writer =
            fixed_node(OperationID(0), first_.data(), second_.data());
        mark({writer});

        local_.complete(*writer);

        const std::optional<ProducerRecord> producer =
            producers_.producer_of(handles_.place(second_.data()));
        ASSERT_TRUE(producer.has_value());
        EXPECT_EQ(producer->node, writer.get());
        EXPECT_EQ(producer->version, version_of(second_.data()));
        EXPECT_EQ(producer->holder, PeerID{});
    }

    /** @brief Tests that a double-buffered node raises what its live list names at its end. */
    TEST_F(Small_LocalCompletion, ANodeWithLiveListsRaisesWhatTheyNameNow)
    {
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        node->offload().live_reads = live_list(1, first_.data());
        node->offload().live_writes = live_list(1, second_.data());
        mark({node});
        const std::uint32_t first_version = version_of(first_.data());
        const std::uint32_t second_version = version_of(second_.data());

        node->offload().live_writes->assign(1, handles_.place(first_.data()));
        local_.complete(*node);

        EXPECT_EQ(version_of(first_.data()), first_version + 1);
        EXPECT_EQ(version_of(second_.data()), second_version);
    }

    /** @brief Tests that a node that wrote a buffer twice or in part raises it once. */
    TEST_F(Small_LocalCompletion, ANodeThatMayNotLeaveStillRaisesWhatItWrote)
    {
        const sushi_ptr<Node> in_part =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        in_part->io_writes_ = {BufferRegion(handles_.place(second_.data()), 0, sizeof(float))};
        mark({in_part});
        const std::uint32_t version = version_of(second_.data());

        local_.complete(*in_part);

        EXPECT_EQ(version_of(second_.data()), version + 1);
    }

    /** @brief Tests that the end of a node the plan cut raises the buffer its parts wrote. */
    TEST_F(Small_LocalCompletion, ANodeWhosePartsArePlacedRaisesWhatTheyWrote)
    {
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        node->placed_split = std::make_shared<Internal::Graph::PlacedSplit>();
        mark({node});
        const std::uint32_t version = version_of(second_.data());

        local_.complete(*node);

        EXPECT_EQ(version_of(second_.data()), version + 1);
    }

    /** @brief Tests that the next run of a node that ended here counts its dispatches anew. */
    TEST_F(Small_LocalCompletion, ANodeThatEndsHereHasNoAttemptLeft)
    {
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        mark({node});
        node->offload_state()->attempts.store(2);

        local_.complete(*node);

        EXPECT_EQ(node->offload_state()->attempts.load(), 0u);
    }
} // namespace OffloadTests
