/**************************************************************************/
/* test_connecting_worker.cpp                                             */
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
 * @file test_connecting_worker.cpp
 * @brief Tests what a TCP worker does with the answers it gets before its master is a peer.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/distributed/tcp_transport.hpp>
#include <SushiRuntime/link_security/master_handshake.hpp>
#include <SushiRuntime/network_socket/listener.hpp>
#include <SushiRuntime/network_socket/socket.hpp>
#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/recording_transport_events.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

#include "foreign_bytes.hpp"
#include "impostor_messages.hpp"
#include "raw_peer.hpp"
#include "sealed_link.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using namespace SushiRuntime::Distributed::Test;

namespace
{
    /** @brief Bounds a wait for an event that a sound worker makes at once. */
    constexpr std::chrono::milliseconds K_LIMIT{10000};

    /** @brief Runs a worker endpoint against a master that the test plays over bare sockets. */
    class Medium_ConnectingWorker : public ::testing::Test
    {
        protected:
            /** @brief Opens the port the worker connects to. */
            void SetUp() override
            {
                ASSERT_TRUE(listener_.listen(Endpoint{"127.0.0.1", 0}, 4).is_ok());
            }

            /** @brief Stops the worker, so no event outlives the recorder. */
            void TearDown() override
            {
                if (worker_ != nullptr)
                    worker_->stop();
            }

            /** @brief Starts the worker, which tries again 10 ms after a failure. */
            void start_worker(TCPWorkerOptions options = sealed_options<TCPWorkerOptions>())
            {
                options.backoff_initial = std::chrono::milliseconds(10);
                options.backoff_ceiling = std::chrono::milliseconds(10);
                worker_ =
                    TCPTransport::make_worker(listener_.local_endpoint(), std::move(options));
                ASSERT_TRUE(worker_->start(events_).is_ok());
            }

            /** @brief Takes the worker's next connection. */
            [[nodiscard]] RawPeer accept()
            {
                Socket accepted;
                EXPECT_TRUE(listener_.accept(accepted, K_LIMIT).is_ok());
                return RawPeer(std::move(accepted));
            }

            /** @brief Takes the worker's next connection and proves the secret to it. */
            [[nodiscard]] RawPeer accept_and_prove()
            {
                RawPeer master = accept();
                const SharedSecret secret = link_secret();
                MasterHandshake handshake(secret.bytes());
                EXPECT_TRUE(master.prove(handshake));
                return master;
            }

            /// @brief The port the worker connects to.
            Listener listener_;

            /// @brief Records the worker's events; declared before the transport it outlives.
            RecordingTransportEvents events_;

            /// @brief The worker.
            std::shared_ptr<TCPTransport> worker_;
    };

    /** @brief Holds an answer to HELLO that no master with the worker's secret gives. */
    struct WrongAnswer
    {
        const char* name;                  /**< The row's name. */
        std::vector<std::byte> (*bytes)(); /**< Builds the answer. */
        PeerRefusalCause cause;            /**< What the worker makes of it. */
    };

    /** @brief Runs a test once per wrong answer. */
    class Medium_WrongAnswer : public Medium_ConnectingWorker,
                               public ::testing::WithParamInterface<WrongAnswer>
    {

    };

    /** @brief Returns the frame of a CHALLENGE whose proof is 32 zeros. */
    std::vector<std::byte> challenge_with_no_proof()
    {
        std::vector<std::byte> frame;
        EXPECT_EQ(Wire::append_frame(impostor_challenge(), 0, frame), Wire::CodecStatus::Ok);
        return frame;
    }

    /** @brief Returns the REJECT that a master of protocol version 6 would send. */
    std::vector<std::byte> reject_of_another_version()
    {
        return frame_of_version(6, MessageType::Reject, 8);
    }

    /** @brief Tests that a worker that never had a master gives up at the first wrong answer. */
    TEST_P(Medium_WrongAnswer, EndsAWorkerThatNeverHadAMaster)
    {
        ASSERT_NO_FATAL_FAILURE(start_worker());
        RawPeer master = accept();
        ASSERT_TRUE(master.read_frame().has_value());

        ASSERT_TRUE(master.write(GetParam().bytes()));

        ASSERT_TRUE(events_.wait_for_abandoned(1, K_LIMIT));
        const std::vector<PeerRefusal> refusals = events_.refusals();
        ASSERT_EQ(refusals.size(), 1u);
        EXPECT_EQ(refusals[0].cause, GetParam().cause);
        EXPECT_TRUE(events_.connected().empty());
    }

    INSTANTIATE_TEST_SUITE_P(
        Answers, Medium_WrongAnswer,
        ::testing::Values(
            WrongAnswer{"AnotherSecret", &challenge_with_no_proof, PeerRefusalCause::WrongProof},
            WrongAnswer{"AnotherVersion", &reject_of_another_version,
                        PeerRefusalCause::VersionMismatch},
            WrongAnswer{"NoFrame", &bytes_of_no_frame, PeerRefusalCause::NotAHandshake}),
        [](const ::testing::TestParamInfo<WrongAnswer>& row)
        {
            return std::string(row.param.name);
        });

    /** @brief Tests that a worker that had a master tries again after a wrong answer. */
    TEST_F(Medium_ConnectingWorker, OneThatHadAMasterTriesAgainAfterAWrongAnswer)
    {
        ASSERT_NO_FATAL_FAILURE(start_worker());
        accept_and_prove().close();
        ASSERT_TRUE(events_.wait_for_losses(1, K_LIMIT));

        RawPeer impostor = accept();
        ASSERT_TRUE(impostor.write(bytes_of_no_frame()));
        ASSERT_TRUE(events_.wait_for_refusals(1, K_LIMIT));
        const RawPeer again = accept_and_prove();

        EXPECT_TRUE(events_.wait_for_connections(2, K_LIMIT));
        EXPECT_EQ(events_.refusals()[0].cause, PeerRefusalCause::NotAHandshake);
        EXPECT_TRUE(events_.abandoned().empty());
    }

    /** @brief Tests that a connection that ends without an answer is tried again. */
    TEST_F(Medium_ConnectingWorker, OneWithoutAnAnswerTriesAgain)
    {
        ASSERT_NO_FATAL_FAILURE(start_worker());

        accept().close();
        const RawPeer again = accept_and_prove();

        EXPECT_TRUE(events_.wait_for_connections(1, K_LIMIT));
        ASSERT_EQ(events_.refusals().size(), 1u);
        EXPECT_EQ(events_.refusals()[0].cause, PeerRefusalCause::ConnectionEnded);
    }

    /** @brief Tests that a master that stays silent is left at the limit and tried again. */
    TEST_F(Medium_ConnectingWorker, OneWithASilentMasterLeavesAtTheLimitAndTriesAgain)
    {
        TCPWorkerOptions options = sealed_options<TCPWorkerOptions>();
        options.handshake_timeout = std::chrono::milliseconds(100);
        ASSERT_NO_FATAL_FAILURE(start_worker(std::move(options)));

        const RawPeer silent = accept();
        const RawPeer again = accept();

        ASSERT_TRUE(events_.wait_for_refusals(1, K_LIMIT));
        EXPECT_EQ(events_.refusals()[0].cause, PeerRefusalCause::TimedOut);
        EXPECT_TRUE(again.is_open());
    }
} // namespace
