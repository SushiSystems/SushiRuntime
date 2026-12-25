/**************************************************************************/
/* test_peer_departure.cpp                                                */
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
 * @file test_peer_departure.cpp
 * @brief Tests PeerDeparture: what a peer that goes leaves behind, and the one line that says so.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include <SushiLog/log/log_level.hpp>

#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/log/sushiruntime_log_project.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/test_runner/log_capture.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/recording_transport_events.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/offload_coordination/peer_departure.hpp>
#include <SushiRuntime/offload_coordination/producer_table.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

#include "offload_rig.hpp"
#include "support/worker_wire.hpp"

namespace OffloadTests
{
    using TestSupport::WorkerWire::decode;

    /** @brief Ends the connections of one registered worker and of a peer that never registered. */
    class Small_PeerDeparture : public OffloadRig
    {
        protected:
            /** @brief Binds the sink the tasks of a lost worker go back to. */
            void SetUp() override
            {
                OffloadRig::SetUp();
                returned_.bind(sink_);
            }

            /** @brief Sends a node that reads first_ and writes second_ to the worker. */
            sushi_ptr<Node> send_node()
            {
                sushi_ptr<Node> node =
                    fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
                mark({node});
                EXPECT_TRUE(dispatcher_.try_offload(*node));
                return node;
            }

            /** @brief Returns a loss with this cause and nothing else. */
            static PeerLoss loss_of(PeerLossCause cause)
            {
                PeerLoss loss;
                loss.cause = cause;
                return loss;
            }

            /// @brief The unit under test.
            PeerDeparture departure_{directory_, pending_, producers_, *master_, returned_};
    };

    /** @brief Tests that a lost worker's task runs again and one WARN names worker and cause. */
    TEST_F(Small_PeerDeparture, ALostWorkersTasksGoBackAndOneLineSaysWhy)
    {
        const TestRunner::LogCapture log;
        const sushi_ptr<Node> node = send_node();
        PeerLoss loss = loss_of(PeerLossCause::IOFailed);
        loss.text = "connection reset";

        departure_.lost(worker_peer_, loss);

        EXPECT_EQ(sink_.resubmitted(), std::vector<Node*>{node.get()});
        EXPECT_EQ(pending_.size(), 0u);
        EXPECT_EQ(directory_.alive_count(), 0u);
        EXPECT_EQ(departure_.statistics().workers_lost, 1u);
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Warn, K_WORKER_NAME));
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Warn, "connection reset"));
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Warn, "; 1 tasks returned"));
        EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 1u);
    }

    /** @brief Tests that the master holds each version again that only the lost worker held. */
    TEST_F(Small_PeerDeparture, AVersionOnlyTheWorkerHeldIsRecordedAsTheMastersAgain)
    {
        const sushi_ptr<Node> node = send_node();
        const GlobalHandle written = handles_.place(second_.data());
        ASSERT_EQ(producers_.producer_of(written)->holder, worker_peer_);

        departure_.lost(worker_peer_, loss_of(PeerLossCause::ClosedByPeer));

        const std::optional<ProducerRecord> producer = producers_.producer_of(written);
        ASSERT_TRUE(producer.has_value());
        EXPECT_EQ(producer->node, node.get());
        EXPECT_EQ(producer->holder, PeerID{});
    }

    /** @brief Tests that the loss a close brings after it changes and logs nothing. */
    TEST_F(Small_PeerDeparture, ASecondCallForThePeerChangesNothing)
    {
        const TestRunner::LogCapture log;
        const sushi_ptr<Node> node = send_node();

        departure_.drop(worker_peer_, "was silent too long");
        departure_.lost(worker_peer_, loss_of(PeerLossCause::ClosedLocally));

        EXPECT_EQ(sink_.resubmitted(), std::vector<Node*>{node.get()});
        EXPECT_EQ(departure_.statistics().workers_lost, 1u);
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Warn, "was silent too long"));
        EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 1u);
    }

    /** @brief Tests that a GOODBYE closes the connection and its reason and text are logged. */
    TEST_F(Small_PeerDeparture, AGoodbyeClosesTheConnectionAndItsReasonIsLogged)
    {
        const TestRunner::LogCapture log;
        Wire::GoodbyeMessage goodbye;
        goodbye.reason = Wire::GoodbyeReason::Shutdown;
        goodbye.text = "maintenance";

        departure_.leave(worker_peer_, goodbye);
        executor_->run_all();

        EXPECT_EQ(worker_events_.losses().size(), 1u);
        EXPECT_EQ(departure_.statistics().workers_lost, 1u);
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Warn, "said GOODBYE ("));
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Warn, "): maintenance"));
    }

    /** @brief Tests that bad bytes are counted whether the transport or a handler found them. */
    TEST_F(Small_PeerDeparture, AMalformedFrameIsCountedWhoeverFoundIt)
    {
        const PeerID stranger = connect_stranger();

        departure_.lost(stranger, loss_of(PeerLossCause::MalformedFrame));
        departure_.drop_malformed(worker_peer_, "sent a TASK_RESULT that does not decode");
        departure_.drop_malformed(worker_peer_, "sent a TASK_RESULT that does not decode");

        EXPECT_EQ(departure_.statistics().closed_malformed, 2u);
    }

    /** @brief Tests that a frame whose seal fails is counted and the line says so. */
    TEST_F(Small_PeerDeparture, AFrameWhoseSealFailsIsCountedAndLogged)
    {
        const TestRunner::LogCapture log;

        departure_.lost(worker_peer_, loss_of(PeerLossCause::BadSeal));

        EXPECT_EQ(departure_.statistics().closed_malformed, 1u);
        EXPECT_EQ(departure_.statistics().workers_lost, 1u);
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Warn, "changed, lost or repeated"));
    }

    /** @brief Tests that a peer that never registered is no worker lost; its cause is logged. */
    TEST_F(Small_PeerDeparture, APeerThatNeverRegisteredIsNoWorkerLost)
    {
        const TestRunner::LogCapture log;
        const PeerID stranger = connect_stranger();

        departure_.lost(stranger, loss_of(PeerLossCause::ClosedByPeer));

        EXPECT_EQ(departure_.statistics().workers_lost, 0u);
        EXPECT_EQ(directory_.alive_count(), 1u);
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Warn, "closed before it registered"));
    }

    /** @brief Tests that a stranger this side closed is not logged a second time as a warning. */
    TEST_F(Small_PeerDeparture, AStrangerThisSideClosedIsLoggedOnlyAtDebug)
    {
        const TestRunner::LogCapture log(K_SUSHIRUNTIME_LOG_PROJECT, SushiLog::LogLevel::Debug);
        const PeerID stranger = connect_stranger();

        departure_.lost(stranger, loss_of(PeerLossCause::ClosedLocally));

        EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 0u);
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Debug, "closed before it registered"));
    }

    /**
     * @brief Tests that a master that leaves tells every peer so, registered or not.
     *
     * It closed the connections without a word, so each worker took it for lost.
     */
    TEST_F(Small_PeerDeparture, Regression_AMasterThatLeavesSaysGoodbyeToEveryPeer)
    {
        connect_stranger();

        departure_.dismiss_all(K_NO_WAIT);
        executor_->run_all();

        const std::vector<RecordedFrame> heard = worker_events_.frames_of(MessageType::Goodbye);
        ASSERT_EQ(heard.size(), 1u);
        EXPECT_EQ(decode<Wire::GoodbyeMessage>(heard[0]).reason, Wire::GoodbyeReason::Detach);
        EXPECT_EQ(second_events_.frame_count(MessageType::Goodbye), 1u);
    }

    /** @brief Tests that a worker sent away is no worker lost and its tasks stay pending. */
    TEST_F(Small_PeerDeparture, AWorkerSentAwayIsNotLostAndItsTasksStayPending)
    {
        const sushi_ptr<Node> node = send_node();
        departure_.dismiss_all(K_NO_WAIT);
        const TestRunner::LogCapture log;

        departure_.lost(worker_peer_, loss_of(PeerLossCause::ClosedByPeer));

        EXPECT_EQ(directory_.standing(worker_peer_), PeerStanding::Unknown);
        EXPECT_EQ(departure_.statistics().workers_lost, 0u);
        EXPECT_EQ(pending_.size(), 1u);
        EXPECT_TRUE(sink_.resubmitted().empty());
        EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 0u);
    }

    /** @brief Tests that one WARN counts the peers that stay past the limit of the wait. */
    TEST_F(Small_PeerDeparture, PeersThatStayPastTheLimitAreCountedInOneWarning)
    {
        const TestRunner::LogCapture log;
        connect_stranger();

        departure_.dismiss_all(K_NO_WAIT);

        EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 1u);
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Warn, "2 peers did not close"));
    }

    /** @brief Tests that a peer that connects while the master leaves is sent away too. */
    TEST_F(Small_PeerDeparture, APeerThatConnectsWhileTheMasterLeavesIsSentAway)
    {
        departure_.dismiss_all(K_NO_WAIT);
        const PeerID late = connect_stranger();

        departure_.dismiss_if_leaving(late);
        executor_->run_all();

        EXPECT_EQ(second_events_.frame_count(MessageType::Goodbye), 1u);
    }

    /** @brief Tests that a peer that connects to a master that serves hears no GOODBYE. */
    TEST_F(Small_PeerDeparture, APeerThatConnectsToAServingMasterStays)
    {
        const PeerID stranger = connect_stranger();

        departure_.dismiss_if_leaving(stranger);
        executor_->run_all();

        EXPECT_EQ(second_events_.frame_count(MessageType::Goodbye), 0u);
    }
} // namespace OffloadTests
