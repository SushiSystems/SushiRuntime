/**************************************************************************/
/* test_worker_handshake.cpp                                              */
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
 * @file test_worker_handshake.cpp
 * @brief Tests WorkerHandshake: its HELLO and the answers it refuses.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/octet_conversion.hpp>
#include <SushiRuntime/link_security/worker_handshake.hpp>
#include <SushiRuntime/wire/handshake_messages.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

#include "handshake_example.hpp"
#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::always;
using TestSupport::bytes_of;
using TestSupport::example_secret;
using TestSupport::example_worker_key;
using TestSupport::never;

namespace
{
    /** @brief Runs the worker's side of the example, which has been opened. */
    class Small_WorkerHandshake : public ::testing::Test
    {
        protected:
            /** @brief Opens the worker and keeps the frame it sends. */
            void SetUp() override
            {
                opening_ = worker_.open();
                ASSERT_EQ(opening_.state, HandshakeState::Open);
            }

            /** @brief Gives the worker the header of a frame and returns the step. */
            HandshakeStep deliver_header(const Wire::FrameHeader& header)
            {
                std::vector<std::byte> bytes;
                Wire::append_frame_header(header, bytes);
                EXPECT_EQ(worker_.wanted(), bytes.size());
                return worker_.take({bytes.data(), bytes.size()});
            }

            /// @brief The cluster's secret, which the worker borrows.
            const std::vector<std::uint8_t> secret_ = example_secret();

            /// @brief The side under test.
            WorkerHandshake worker_{bytes_of(secret_), always(example_worker_key())};

            /// @brief What the worker opened with.
            HandshakeStep opening_;
    };
} // namespace

/** @brief Tests that the worker opens with a HELLO that holds its public key and nothing else. */
TEST_F(Small_WorkerHandshake, OpenRepliesHelloWithTheWorkersKey)
{
    Wire::HelloMessage hello;
    hello.worker_key = to_wire(example_worker_key().public_half);
    std::vector<std::byte> expected;
    ASSERT_EQ(Wire::append_frame(hello, 0, expected), Wire::CodecStatus::Ok);

    EXPECT_EQ(opening_.reply, expected);
}

/** @brief Tests that a worker without random numbers sends nothing and says why. */
TEST(Small_WorkerHandshakeOpening, OpenRefusesWithoutAKeyOfItsOwn)
{
    WorkerHandshake worker({}, never());

    const HandshakeStep step = worker.open();

    EXPECT_EQ(step.state, HandshakeState::Refused);
    EXPECT_EQ(step.refusal.cause, PeerRefusalCause::NoKey);
    EXPECT_EQ(step.refusal.text, "no random numbers");
    EXPECT_TRUE(step.reply.empty());
}

/** @brief Tests that a CHALLENGE whose key gives zero for every private key is refused. */
TEST_F(Small_WorkerHandshake, TakeRefusesAChallengeWithAKeyOfSmallOrder)
{
    std::vector<std::byte> challenge;
    ASSERT_EQ(Wire::append_frame(Wire::ChallengeMessage(), 0, challenge), Wire::CodecStatus::Ok);
    const std::size_t header = worker_.wanted();
    ASSERT_EQ(worker_.take({challenge.data(), header}).state, HandshakeState::Open);

    const HandshakeStep step =
        worker_.take({challenge.data() + header, challenge.size() - header});

    EXPECT_EQ(step.state, HandshakeState::Refused);
    EXPECT_EQ(step.refusal.cause, PeerRefusalCause::NotAHandshake);
    EXPECT_FALSE(step.refusal.text.empty());
    EXPECT_TRUE(step.reply.empty());
}

/** @brief Tests that a master of another version is refused with the version it speaks. */
TEST_F(Small_WorkerHandshake, TakeRefusesAnotherVersionAndNamesIt)
{
    const HandshakeStep step =
        deliver_header(Wire::FrameHeader{8, MessageType::Reject, 0, 40});

    EXPECT_EQ(step.state, HandshakeState::Refused);
    EXPECT_EQ(step.refusal.cause, PeerRefusalCause::VersionMismatch);
    EXPECT_EQ(step.refusal.peer_version, 8u);
}

/** @brief Tests that a master that skips its proof is refused at the header. */
TEST_F(Small_WorkerHandshake, TakeRefusesAWelcomeInPlaceOfAChallenge)
{
    const HandshakeStep step = deliver_header(
        Wire::FrameHeader{Wire::K_PROTOCOL_VERSION, MessageType::Welcome, 0, 24});

    EXPECT_EQ(step.state, HandshakeState::Refused);
    EXPECT_EQ(step.refusal.cause, PeerRefusalCause::NotAHandshake);
    EXPECT_TRUE(step.reply.empty());
}
