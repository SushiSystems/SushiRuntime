/**************************************************************************/
/* test_result_settler.cpp                                                */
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
 * @file test_result_settler.cpp
 * @brief Tests ResultSettler: a whole, a missing and a torn result, of a node and of a part.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiLog/log/log_level.hpp>

#include <SushiRuntime/buffer_exchange/chunk_status.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/log/sushiruntime_log_project.hpp>
#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/test_runner/log_capture.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/offload_coordination/device_pick.hpp>
#include <SushiRuntime/offload_coordination/producer_table.hpp>
#include <SushiRuntime/offload_coordination/result_settler.hpp>
#include <SushiRuntime/offload_coordination/task_sender.hpp>

#include "offload_rig.hpp"
#include "recording_part_end.hpp"
#include "support/worker_wire.hpp"

namespace OffloadTests
{
    /** @brief Answers tasks the dispatcher sent, as their worker would. */
    class Small_ResultSettler : public OffloadRig
    {
        protected:
            /** @brief Binds the sink every node goes back to. */
            void SetUp() override
            {
                OffloadRig::SetUp();
                returned_.bind(sink_);
            }

            /** @brief Sends a node that reads @p read and writes second_; returns its dispatch. */
            Wire::TaskDispatchMessage send_node(void* read)
            {
                node_ = fixed_node(K_KNOWN_OPERATION, read, second_.data());
                node_->metadata.name = "update";
                mark({node_});
                EXPECT_TRUE(dispatcher_.try_offload(*node_));
                return dispatch_at(0);
            }

            /** @brief Sends part 1 of a node that updates the first eight bytes of second_. */
            Wire::TaskDispatchMessage send_part()
            {
                const BufferHandle updated = *buffers_.lookup(handles_.place(second_.data()));
                Wire::TaskDispatchMessage dispatch = TestSupport::WorkerWire::dispatch_of(
                    task_sender_.allocate_task_id(), K_KNOWN_OPERATION, {updated}, {updated});
                dispatch.part_last = 2;
                dispatch.part_outputs = {Wire::PartOutput{0, ByteRuns{0, 8, 8, 1}}};
                EXPECT_TRUE(
                    pick_by_device(directory_, WorkerDevice{worker_peer_.value, K_WORKER_DEVICE})
                        .has_value());
                node_ = make_sushi<Node>();
                OutgoingTask task{*node_, worker_peer_};
                task.part = PartReturn{&end_, 1};
                EXPECT_EQ(task_sender_.send(dispatch, task), TaskSendStatus::Queued);
                return dispatch;
            }

            /** @brief Lands the first @p count bytes of worker_bytes_ as the output of a task. */
            void land_output(const Wire::TaskDispatchMessage& dispatch, std::size_t count)
            {
                Wire::BufferChunkMessage chunk;
                chunk.purpose = Wire::ChunkPurpose::TaskOutput;
                chunk.task_id = dispatch.task_id;
                chunk.handle = dispatch.outputs.at(0);
                chunk.data = span<const std::byte>(worker_bytes_.data(), count);
                ASSERT_EQ(exchange_.apply_output_chunk(worker_peer_, chunk, true),
                          ChunkStatus::Completed);
            }

            /** @brief Settles the result a worker sends for a task. */
            void settle(std::uint64_t task_id, Wire::TaskResultStatus status =
                                                   Wire::TaskResultStatus::Succeeded)
            {
                Wire::TaskResultMessage result;
                result.task_id = task_id;
                result.status = status;
                settler_.settle(worker_peer_, result);
            }

            /** @brief Holds a node that waits for a slot of the worker. */
            void hold(Node& node)
            {
                ASSERT_EQ(held_.hold(node, std::chrono::steady_clock::time_point::max(),
                                     held_.releases()),
                          HoldStatus::Held);
            }

            /// @brief The bytes the worker computed for second_.
            std::vector<std::byte> worker_bytes_ =
                TestSupport::WorkerWire::counting_bytes(sizeof(Storage), 1);

            /// @brief The node whose task is out.
            sushi_ptr<Node> node_;

            /// @brief Takes the end of each part.
            RecordingPartEnd end_;

            /// @brief The unit under test.
            ResultSettler settler_{pending_,   exchange_, directory_,
                                   producers_, local_,    returned_};
    };

    /** @brief Tests that a whole result completes its node, whose data the master then holds. */
    TEST_F(Small_ResultSettler, AWholeResultCompletesItsNode)
    {
        const Wire::TaskDispatchMessage dispatch = send_node(first_.data());
        land_output(dispatch, sizeof(Storage));

        settle(dispatch.task_id);

        EXPECT_EQ(sink_.completed_remote(), std::vector<Node*>{node_.get()});
        EXPECT_EQ(bytes_of(second_), worker_bytes_);
        EXPECT_EQ(settler_.completed(), 1u);
        EXPECT_EQ(worker_inflight(), 0u);
        const std::optional<ProducerRecord> producer =
            producers_.producer_of(handles_.place(second_.data()));
        ASSERT_TRUE(producer.has_value());
        EXPECT_EQ(producer->holder, PeerID{});
    }

    /** @brief Tests that a whole result offers its slot to the nodes held for one. */
    TEST_F(Small_ResultSettler, AWholeResultOffersTheHeldNodesAgain)
    {
        const Wire::TaskDispatchMessage dispatch = send_node(first_.data());
        land_output(dispatch, sizeof(Storage));
        const sushi_ptr<Node> waiting = make_sushi<Node>();
        hold(*waiting);

        settle(dispatch.task_id);

        EXPECT_EQ(sink_.resubmitted(), std::vector<Node*>{waiting.get()});
    }

    /** @brief Tests that a success whose output never came whole runs the node again. */
    TEST_F(Small_ResultSettler, ASuccessWithoutItsOutputRunsTheNodeAgain)
    {
        const Wire::TaskDispatchMessage dispatch = send_node(first_.data());
        const std::uint32_t sent_version = version_of(second_.data());

        settle(dispatch.task_id);

        EXPECT_EQ(sink_.resubmitted(), std::vector<Node*>{node_.get()});
        EXPECT_TRUE(sink_.completed_remote().empty());
        EXPECT_EQ(version_of(second_.data()), sent_version + 1);
        EXPECT_EQ(settler_.completed(), 0u);
        EXPECT_EQ(worker_inflight(), 0u);
    }

    /** @brief Tests that a failure runs the node again and one line says why it failed. */
    TEST_F(Small_ResultSettler, AFailedResultRunsTheNodeAgainAndSaysWhy)
    {
        const Wire::TaskDispatchMessage dispatch = send_node(first_.data());
        const TestRunner::LogCapture log(K_SUSHIRUNTIME_LOG_PROJECT, SushiLog::LogLevel::Debug);

        settle(dispatch.task_id, Wire::TaskResultStatus::KernelFailed);

        EXPECT_EQ(sink_.resubmitted(), std::vector<Node*>{node_.get()});
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Debug,
                                    "without a whole result (the kernel failed); its node is "
                                    "offered again"));
    }

    /** @brief Tests that a result nobody waits for changes nothing. */
    TEST_F(Small_ResultSettler, AResultOfATaskThatIsNotOutChangesNothing)
    {
        const Wire::TaskDispatchMessage dispatch = send_node(first_.data());

        settle(dispatch.task_id + 1);

        EXPECT_EQ(pending_.size(), 1u);
        EXPECT_EQ(worker_inflight(), 1u);
        EXPECT_TRUE(sink_.resubmitted().empty());
    }

    /** @brief Tests that a half-written update ends the run, and no copy of it stays current. */
    TEST_F(Small_ResultSettler, Regression_ATornResultEndsTheRunAndIsNotRunAgain)
    {
        const Wire::TaskDispatchMessage dispatch = send_node(second_.data());
        land_output(dispatch, sizeof(Storage));
        const std::uint32_t sent_version = version_of(second_.data());
        memory_.refuse_next_copy();

        settle(dispatch.task_id);

        ASSERT_EQ(sink_.failures().size(), 1u);
        const Error& error = sink_.failures().front().second;
        EXPECT_EQ(error.code, ErrorCode::DeviceLost);
        EXPECT_NE(error.message.find("\"update\""), std::string::npos) << error.message;
        EXPECT_TRUE(sink_.resubmitted().empty());
        EXPECT_EQ(version_of(second_.data()), sent_version + 1);
        EXPECT_EQ(worker_inflight(), 0u);
        EXPECT_EQ(node_->offload_state()->attempts.load(), 0u);
    }

    /** @brief Tests that a torn result offers the nodes held for its slot again. */
    TEST_F(Small_ResultSettler, ATornResultOffersTheHeldNodesAgain)
    {
        const Wire::TaskDispatchMessage dispatch = send_node(second_.data());
        land_output(dispatch, sizeof(Storage));
        const sushi_ptr<Node> waiting = make_sushi<Node>();
        hold(*waiting);
        memory_.refuse_next_copy();

        settle(dispatch.task_id);

        EXPECT_EQ(sink_.resubmitted(), std::vector<Node*>{waiting.get()});
    }

    /** @brief Tests that a whole part completes through its own end and not through the sink. */
    TEST_F(Small_ResultSettler, AWholePartCompletesThroughItsPartEnd)
    {
        const Wire::TaskDispatchMessage dispatch = send_part();
        land_output(dispatch, 8);

        settle(dispatch.task_id);

        EXPECT_EQ(end_.completed, 1u);
        EXPECT_TRUE(sink_.completed_remote().empty());
        EXPECT_EQ(settler_.completed(), 1u);
        EXPECT_EQ(worker_inflight(), 0u);
    }

    /** @brief Tests that a torn part ends its run through its own end, not through the sink. */
    TEST_F(Small_ResultSettler, ATornPartEndsItsRunThroughItsPartEnd)
    {
        const Wire::TaskDispatchMessage dispatch = send_part();
        land_output(dispatch, 8);
        memory_.refuse_next_copy();

        settle(dispatch.task_id);

        ASSERT_EQ(end_.errors.size(), 1u);
        EXPECT_EQ(end_.errors.front().code, ErrorCode::DeviceLost);
        EXPECT_TRUE(end_.reruns.empty());
        EXPECT_TRUE(sink_.failures().empty());
    }

    /** @brief Tests that a worker that runs no part gets none again and its part runs here. */
    TEST_F(Small_ResultSettler, AWorkerThatRunsNoPartIsRefusedFurtherParts)
    {
        const Wire::TaskDispatchMessage dispatch = send_part();

        settle(dispatch.task_id, Wire::TaskResultStatus::PartUnsupported);

        EXPECT_EQ(end_.reruns, std::vector<std::size_t>{1});
        EXPECT_FALSE(
            pick_by_device(directory_, WorkerDevice{worker_peer_.value, K_WORKER_DEVICE})
                .has_value());
    }
} // namespace OffloadTests
