/**************************************************************************/
/* test_task_sender.cpp                                                   */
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
 * @file test_task_sender.cpp
 * @brief Tests TaskSender: who owns the node of a task that was sent, refused or taken over.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/handle/handle_status.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/offload_coordination/task_sender.hpp>

#include "offload_rig.hpp"
#include "support/worker_wire.hpp"

namespace OffloadTests
{
    using std::chrono::milliseconds;

    namespace
    {
        /** @brief Names a peer the master endpoint has no connection to. */
        constexpr PeerID K_STRANGER{99};

        /** @brief Refuses every send, after a removal on another thread took each task over. */
        class OvertakenTransport final : public Transport
        {
            public:
                /** @brief Builds a transport whose sends a removal from a table overtakes. */
                explicit OvertakenTransport(PendingTasks& pending) noexcept : pending_(pending)
                {

                }

                TransportResult start(TransportEvents&) override
                {
                    return {};
                }

                void stop() noexcept override
                {

                }

                SendStatus send(PeerID, MessageType, span<const std::byte>) override
                {
                    pending_.drain(removed);
                    return SendStatus::UnknownPeer;
                }

                SendStatus send_stream(PeerID, std::unique_ptr<FrameSource>) override
                {
                    return SendStatus::UnknownPeer;
                }

                void close_peer(PeerID) noexcept override
                {

                }

                TransportStatistics statistics() const noexcept override
                {
                    return {};
                }

                std::vector<PendingTask> removed; /**< The tasks the removal took. */

            private:
                /// @brief The table the removal takes the tasks from.
                PendingTasks& pending_;
        };

        /** @brief Sends tasks that read first_ and write second_. */
        class TaskSenderRig : public OffloadRig
        {
            protected:
                using OffloadRig::OffloadRig;

                /** @brief Returns a dispatch of a whole task under a new id. */
                Wire::TaskDispatchMessage dispatch()
                {
                    return TestSupport::WorkerWire::dispatch_of(
                        task_sender_.allocate_task_id(), K_KNOWN_OPERATION,
                        {shared_handle(first_.data())}, {shared_handle(second_.data())});
                }

                /** @brief Returns the wire handle of a shared buffer. */
                BufferHandle shared_handle(void* address)
                {
                    return buffers_.lookup(handles_.place(address)).value_or(BufferHandle{});
                }

                /// @brief The node the tasks stand for.
                sushi_ptr<Node> node_ = make_sushi<Node>();
        };
    } // namespace

    /** @brief Sends tasks over a master endpoint with the usual control queue. */
    class Small_TaskSender : public TaskSenderRig
    {
    };

    /** @brief Sends tasks over a master endpoint whose control queue refuses every send. */
    class Small_TaskSenderFullQueue : public TaskSenderRig
    {
        protected:
            /** @brief Builds the rig with a queue of no frames. */
            Small_TaskSenderFullQueue() : TaskSenderRig(K_NO_QUEUE)
            {

            }
    };

    /** @brief Tests that the pending table owns the node of a task that is on its way. */
    TEST_F(Small_TaskSender, AQueuedTaskIsPendingOnItsWorkerAndArrives)
    {
        const Wire::TaskDispatchMessage message = dispatch();

        EXPECT_EQ(task_sender_.send(message, OutgoingTask{*node_, worker_peer_}),
                  TaskSendStatus::Queued);

        EXPECT_EQ(dispatch_at(0).task_id, message.task_id);
        const std::vector<PendingTask> tasks = take_tasks();
        ASSERT_EQ(tasks.size(), 1u);
        EXPECT_EQ(tasks[0].task_id, message.task_id);
        EXPECT_EQ(tasks[0].node, node_.get());
        EXPECT_EQ(tasks[0].worker, worker_peer_);
        ASSERT_EQ(tasks[0].outputs.size(), 1u);
        EXPECT_EQ(tasks[0].outputs[0].id, handles_.place(second_.data()));
    }

    /** @brief Tests that a task's own deadline runs from the moment it leaves. */
    TEST_F(Small_TaskSender, ATasksOwnDeadlineRunsFromTheMomentItLeaves)
    {
        OutgoingTask task{*node_, worker_peer_};
        task.deadline = milliseconds(20);

        ASSERT_EQ(task_sender_.send(dispatch(), task), TaskSendStatus::Queued);

        const std::chrono::steady_clock::duration tick(1);
        EXPECT_EQ(pending_.earliest_deadline(), steady_time(*clock_) + milliseconds(20) + tick);
    }

    /** @brief Tests that a send a full queue refuses leaves nothing out and is counted. */
    TEST_F(Small_TaskSenderFullQueue, AFullQueueLeavesTheNodeToTheCallerAndIsCounted)
    {
        EXPECT_EQ(task_sender_.send(dispatch(), OutgoingTask{*node_, worker_peer_}),
                  TaskSendStatus::Refused);

        EXPECT_EQ(pending_.size(), 0u);
        EXPECT_EQ(task_sender_.queue_full(), 1u);
    }

    /** @brief Tests that a peer that is gone refuses the task and counts no full queue. */
    TEST_F(Small_TaskSender, APeerThatIsGoneLeavesTheNodeToTheCaller)
    {
        EXPECT_EQ(task_sender_.send(dispatch(), OutgoingTask{*node_, K_STRANGER}),
                  TaskSendStatus::Refused);

        EXPECT_EQ(pending_.size(), 0u);
        EXPECT_EQ(task_sender_.queue_full(), 0u);
    }

    /** @brief Tests that a task whose buffer has no live instance is not sent. */
    TEST_F(Small_TaskSender, ATaskOverABufferWithNoInstanceIsRefused)
    {
        const Wire::TaskDispatchMessage message = dispatch();
        ASSERT_EQ(handles_.retire(first_.data()), HandleStatus::Ok);

        EXPECT_EQ(task_sender_.send(message, OutgoingTask{*node_, worker_peer_}),
                  TaskSendStatus::Refused);

        EXPECT_TRUE(offered().empty());
        EXPECT_EQ(pending_.size(), 0u);
    }

    /** @brief Tests that nothing leaves once the pending table is closed. */
    TEST_F(Small_TaskSender, AClosedTableRefusesTheTask)
    {
        pending_.close();

        EXPECT_EQ(task_sender_.send(dispatch(), OutgoingTask{*node_, worker_peer_}),
                  TaskSendStatus::Refused);

        EXPECT_TRUE(offered().empty());
    }

    /** @brief Tests that a node a removal took over during a refused send is not given back. */
    TEST_F(Small_TaskSender, ATaskARemovalTookOverIsNotTheCallersAnyMore)
    {
        OvertakenTransport transport(pending_);
        TaskSender sender(pending_, exchange_, transport, *clock_);

        EXPECT_EQ(sender.send(dispatch(), OutgoingTask{*node_, worker_peer_}),
                  TaskSendStatus::TakenBack);

        ASSERT_EQ(transport.removed.size(), 1u);
        EXPECT_EQ(transport.removed[0].node, node_.get());
    }
} // namespace OffloadTests
