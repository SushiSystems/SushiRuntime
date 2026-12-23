/**************************************************************************/
/* test_node_sender.cpp                                                   */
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
 * @file test_node_sender.cpp
 * @brief Tests NodeSender: what a dispatch says of its node, and the bytes its worker then reads.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/cluster_load/placement_decision.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/offload_coordination/current_handles.hpp>
#include <SushiRuntime/offload_coordination/producer_table.hpp>

#include "offload_rig.hpp"

namespace OffloadTests
{
    namespace
    {
        /** @brief Holds the index of the worker's device a test's task goes to. */
        constexpr std::size_t K_TARGET_DEVICE = 1;

        /** @brief Marks nodes and sends each to the first worker. */
        class NodeSenderRig : public OffloadRig
        {
            protected:
                using OffloadRig::OffloadRig;

                /** @brief Sends a marked node; returns what the sender said. */
                bool send(Node& node)
                {
                    CurrentHandles handles;
                    EXPECT_TRUE(handles.read(buffers_, *node.offload_state()));
                    const RunOnWorker target{static_cast<int>(worker_peer_.value),
                                             K_TARGET_DEVICE, std::nullopt};
                    return node_sender_.send(node, target, handles);
                }

                /** @brief Returns the bytes the worker gets when it pulls an input. */
                std::vector<std::byte> pulled(const BufferHandle& input)
                {
                    OutboundFrame frame;
                    const std::unique_ptr<FrameSource> stream =
                        exchange_.serve_pull(worker_peer_, input.id, input.version);
                    EXPECT_EQ(stream->next(frame), FrameSourceStatus::FinalFrame);
                    Wire::BufferChunkMessage chunk;
                    const span<const std::byte> payload(frame.payload.data(),
                                                        frame.payload.size());
                    EXPECT_TRUE(Wire::BufferChunkMessage::decode(payload, chunk).ok());
                    return {chunk.data.begin(), chunk.data.end()};
                }
        };
    } // namespace

    /** @brief Sends nodes over a master endpoint with the usual control queue. */
    class Small_NodeSender : public NodeSenderRig
    {
    };

    /** @brief Sends nodes over a master endpoint whose control queue refuses every send. */
    class Small_NodeSenderFullQueue : public NodeSenderRig
    {
        protected:
            /** @brief Builds the rig with a queue of no frames. */
            Small_NodeSenderFullQueue() : NodeSenderRig(K_NO_QUEUE)
            {

            }
    };

    /** @brief Tests that a dispatch describes its node and names the version it will write. */
    TEST_F(Small_NodeSender, ADispatchDescribesItsNodeAndTheVersionItWrites)
    {
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        node->metadata.name = "scale";
        mark({node});
        const std::uint32_t read_version = version_of(first_.data());
        const std::uint32_t written_version = version_of(second_.data());

        ASSERT_TRUE(send(*node));

        const Wire::TaskDispatchMessage dispatch = dispatch_at(0);
        EXPECT_EQ(dispatch.operation, K_KNOWN_OPERATION);
        EXPECT_EQ(dispatch.name, "scale");
        EXPECT_EQ(dispatch.device_index, K_TARGET_DEVICE);
        EXPECT_TRUE(dispatch.runs_whole());
        ASSERT_EQ(dispatch.inputs.size(), 1u);
        EXPECT_EQ(dispatch.inputs[0].id, handles_.place(first_.data()));
        EXPECT_EQ(dispatch.inputs[0].version, read_version);
        ASSERT_EQ(dispatch.outputs.size(), 1u);
        EXPECT_EQ(dispatch.outputs[0].id, handles_.place(second_.data()));
        EXPECT_EQ(dispatch.outputs[0].version, written_version + 1);
        EXPECT_EQ(version_of(second_.data()), written_version + 1);
    }

    /** @brief Tests that the task that is out is the producer of the version it writes. */
    TEST_F(Small_NodeSender, TheTaskIsTheProducerOfTheVersionItWrites)
    {
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        mark({node});

        ASSERT_TRUE(send(*node));

        const std::optional<ProducerRecord> producer =
            producers_.producer_of(handles_.place(second_.data()));
        ASSERT_TRUE(producer.has_value());
        EXPECT_EQ(producer->node, node.get());
        EXPECT_EQ(producer->task_id, dispatch_at(0).task_id);
        EXPECT_EQ(producer->holder, worker_peer_);
    }

    /** @brief Tests that a task moves the instances its node would use on this machine. */
    TEST_F(Small_NodeSender, Regression_ATaskReadsTheInstancesOfItsNodesDevice)
    {
        Storage on_second{};
        on_second.fill(2.0f);
        handles_.add_instance(handles_.place(first_.data()), on_second.data(), 1);
        placement_.record(handles_.place(second_.data()), 1);
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        mark({node});

        ASSERT_TRUE(send(*node));

        EXPECT_EQ(pulled(dispatch_at(0).inputs.at(0)), bytes_of(on_second));
    }

    /** @brief Tests that a node that ran before moves the instances of the device it ran on. */
    TEST_F(Small_NodeSender, ATaskReadsTheInstancesOfTheDeviceItsNodeFirstRanOn)
    {
        Storage on_second{};
        on_second.fill(2.0f);
        handles_.add_instance(handles_.place(first_.data()), on_second.data(), 1);
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        node->cached_queue_index_ = 1;
        node->locality_checked_ = true;
        mark({node});

        ASSERT_TRUE(send(*node));

        EXPECT_EQ(pulled(dispatch_at(0).inputs.at(0)), bytes_of(on_second));
    }

    /** @brief Tests that a node this machine cannot run stays, before an attempt is counted. */
    TEST_F(Small_NodeSender, ANodeWithNoDeviceHereStaysBeforeAnAttempt)
    {
        placement_.record(handles_.place(second_.data()), 1);
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        node->place_on(0);
        mark({node});
        const std::uint32_t version = version_of(second_.data());

        EXPECT_FALSE(send(*node));

        EXPECT_TRUE(offered().empty());
        EXPECT_EQ(node->offload_state()->attempts.load(), 0u);
        EXPECT_EQ(version_of(second_.data()), version);
    }

    /** @brief Tests that a refused send counts its attempt and keeps the version it named. */
    TEST_F(Small_NodeSenderFullQueue, ARefusedSendKeepsTheAttemptAndTheRaisedVersion)
    {
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        mark({node});
        const std::uint32_t version = version_of(second_.data());

        EXPECT_FALSE(send(*node));

        EXPECT_EQ(pending_.size(), 0u);
        EXPECT_EQ(node->offload_state()->attempts.load(), 1u);
        EXPECT_EQ(version_of(second_.data()), version + 1);
    }
} // namespace OffloadTests
