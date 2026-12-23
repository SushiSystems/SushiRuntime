/**************************************************************************/
/* test_unproved_connections.cpp                                          */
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
 * @file test_unproved_connections.cpp
 * @brief Tests what a TCP master does with connections that have not proved the secret.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/distributed/tcp_transport.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/recording_transport_events.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/handshake_messages.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include "foreign_bytes.hpp"
#include "impostor_messages.hpp"
#include "raw_peer.hpp"
#include "sealed_link.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using namespace SushiRuntime::Distributed::Test;

namespace
{
    /** @brief Bounds a wait for an event that a sound master makes at once. */
    constexpr std::chrono::milliseconds K_LIMIT{10000};

    /** @brief Holds the time between two bytes of a connection that sends one at a time. */
    constexpr std::chrono::milliseconds K_BEAT{50};

    /**
     * @brief Writes bytes one per beat until the other end closes the link.
     * @return The number of bytes written.
     */
    std::size_t drip(RawPeer& peer, const std::vector<std::byte>& bytes)
    {
        std::size_t written = 0;
        while (written < bytes.size() && peer.write({bytes[written]}))
        {
            ++written;
            std::this_thread::sleep_for(K_BEAT);
        }
        return written;
    }

    /** @brief Runs a TCP master that holds the secret and records what it tells. */
    class Medium_UnprovedConnection : public ::testing::Test
    {
        protected:
            /** @brief Starts the master on a free loopback port. */
            void start_master(TCPMasterOptions options = sealed_options<TCPMasterOptions>())
            {
                master_ = TCPTransport::make_master(std::move(options));
                ASSERT_TRUE(master_->start(master_events_).is_ok());
            }

            /** @brief Starts a master that ends each handshake at @p limit. */
            void start_master_with_limit(std::chrono::milliseconds limit)
            {
                TCPMasterOptions options = sealed_options<TCPMasterOptions>();
                options.handshake_timeout = limit;
                start_master(std::move(options));
            }

            /** @brief Stops the master, so no event outlives the recorder. */
            void TearDown() override
            {
                if (master_ != nullptr)
                    master_->stop();
            }

            /** @brief Waits for a refusal and returns the first one's description. */
            [[nodiscard]] PeerRefusal first_refusal() const
            {
                EXPECT_TRUE(master_events_.wait_for_refusals(1, K_LIMIT));
                const std::vector<PeerRefusal> refusals = master_events_.refusals();
                return refusals.empty() ? PeerRefusal() : refusals.front();
            }

            /// @brief Records the master's events; declared before the transport it outlives.
            RecordingTransportEvents master_events_;

            /// @brief The master.
            std::shared_ptr<TCPTransport> master_;
    };

    /** @brief Tests that silent connections that fill every place keep no worker out. */
    TEST_F(Medium_UnprovedConnection, SilentOnesThatFillEveryPlaceKeepNoWorkerOut)
    {
        TCPMasterOptions options = sealed_options<TCPMasterOptions>();
        options.max_unproved_peers = 2;
        ASSERT_NO_FATAL_FAILURE(start_master(std::move(options)));
        RawPeer oldest(master_->local_endpoint());
        const RawPeer other(master_->local_endpoint());
        ASSERT_TRUE(oldest.is_open());
        ASSERT_TRUE(other.is_open());

        RecordingTransportEvents worker_events;
        const std::shared_ptr<TCPTransport> worker = TCPTransport::make_worker(
            master_->local_endpoint(), sealed_options<TCPWorkerOptions>());
        ASSERT_TRUE(worker->start(worker_events).is_ok());

        EXPECT_TRUE(worker_events.wait_for_connections(1, K_LIMIT));
        EXPECT_TRUE(master_events_.wait_for_connections(1, K_LIMIT));
        EXPECT_EQ(first_refusal().cause, PeerRefusalCause::PlaceTaken);
        EXPECT_TRUE(oldest.is_closed_unanswered());
    }

    /** @brief Tests that a connection that sends nothing is closed at the handshake's limit. */
    TEST_F(Medium_UnprovedConnection, ASilentOneIsClosedAtTheLimit)
    {
        ASSERT_NO_FATAL_FAILURE(start_master_with_limit(std::chrono::milliseconds(100)));
        RawPeer silent(master_->local_endpoint());

        EXPECT_TRUE(silent.is_closed_unanswered());

        EXPECT_EQ(first_refusal().cause, PeerRefusalCause::TimedOut);
        EXPECT_TRUE(master_events_.connected().empty());
    }

    /** @brief Tests that the bytes a connection sends do not move the handshake's limit. */
    TEST_F(Medium_UnprovedConnection, OneThatSendsAByteAtATimeIsClosedAtTheLimit)
    {
        ASSERT_NO_FATAL_FAILURE(start_master_with_limit(std::chrono::milliseconds(200)));
        RawPeer slow(master_->local_endpoint());
        std::vector<std::byte> hello;
        ASSERT_EQ(Wire::append_frame(Wire::HelloMessage(), 0, hello), Wire::CodecStatus::Ok);

        EXPECT_LT(drip(slow, hello), hello.size());

        EXPECT_EQ(first_refusal().cause, PeerRefusalCause::TimedOut);
    }

    /** @brief Tests that a wrong proof closes its connection without an answer. */
    TEST_F(Medium_UnprovedConnection, OneWithAWrongProofGetsNoAnswer)
    {
        ASSERT_NO_FATAL_FAILURE(start_master());
        RawPeer impostor(master_->local_endpoint());
        ASSERT_TRUE(impostor.send(impostor_hello()));
        const std::optional<RawFrame> challenge = impostor.read_frame();
        ASSERT_TRUE(challenge.has_value());
        ASSERT_EQ(challenge->type, MessageType::Challenge);

        ASSERT_TRUE(impostor.send(Wire::ProofMessage()));

        EXPECT_TRUE(impostor.is_closed_unanswered());
        EXPECT_EQ(first_refusal().cause, PeerRefusalCause::WrongProof);
        EXPECT_TRUE(master_events_.connected().empty());
    }

    /** @brief Tests that a HELLO of another version is answered with the master's version. */
    TEST_F(Medium_UnprovedConnection, OneOfAnotherVersionIsToldTheMastersVersion)
    {
        constexpr std::uint16_t K_OTHER_VERSION = 6;
        ASSERT_NO_FATAL_FAILURE(start_master());
        RawPeer old(master_->local_endpoint());

        ASSERT_TRUE(old.write(frame_of_version(K_OTHER_VERSION, MessageType::Hello, 100)));

        const std::optional<RawFrame> answer = old.read_frame();
        ASSERT_TRUE(answer.has_value());
        ASSERT_EQ(answer->type, MessageType::Reject);
        Wire::RejectMessage reject;
        ASSERT_TRUE(
            Wire::RejectMessage::decode({answer->payload.data(), answer->payload.size()}, reject)
                .ok());
        EXPECT_EQ(reject.reason, Wire::RejectReason::Version);
        EXPECT_EQ(reject.sender_version, Wire::K_PROTOCOL_VERSION);
        const PeerRefusal refusal = first_refusal();
        EXPECT_EQ(refusal.cause, PeerRefusalCause::VersionMismatch);
        EXPECT_EQ(refusal.peer_version, K_OTHER_VERSION);
    }

    /** @brief Tests that bytes that open no frame close their connection without an answer. */
    TEST_F(Medium_UnprovedConnection, OneWithBytesThatOpenNoFrameGetsNoAnswer)
    {
        ASSERT_NO_FATAL_FAILURE(start_master());
        RawPeer browser(master_->local_endpoint());

        ASSERT_TRUE(browser.write(bytes_of_no_frame()));

        EXPECT_TRUE(browser.is_closed_unanswered());
        EXPECT_EQ(first_refusal().cause, PeerRefusalCause::NotAHandshake);
    }
} // namespace
