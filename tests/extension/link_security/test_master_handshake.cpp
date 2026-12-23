/**************************************************************************/
/* test_master_handshake.cpp                                              */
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
 * @file test_master_handshake.cpp
 * @brief Tests MasterHandshake: what it answers and what it refuses.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/link_keys.hpp>
#include <SushiRuntime/link_security/master_handshake.hpp>
#include <SushiRuntime/link_security/octet_conversion.hpp>
#include <SushiRuntime/wire/handshake_messages.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include "handshake_example.hpp"
#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::always;
using TestSupport::bytes_of;
using TestSupport::example_master_key;
using TestSupport::example_secret;
using TestSupport::example_shared_value;
using TestSupport::example_worker_key;
using TestSupport::never;

namespace
{
    /** @brief Gives a master the first bytes it wants, then the rest of a frame. */
    HandshakeStep deliver(MasterHandshake& master, const std::vector<std::byte>& frame)
    {
        const std::size_t header = std::min(master.wanted(), frame.size());
        HandshakeStep step = master.take({frame.data(), header});
        if (step.state == HandshakeState::Open && header < frame.size())
            step = master.take({frame.data() + header, frame.size() - header});
        return step;
    }

    /** @brief Returns the frame that carries a message. */
    template <typename Message>
    std::vector<std::byte> frame_of(const Message& message)
    {
        std::vector<std::byte> frame;
        EXPECT_EQ(Wire::append_frame(message, 0, frame), Wire::CodecStatus::Ok);
        return frame;
    }

    /** @brief Returns the HELLO that carries a public key. */
    std::vector<std::byte> hello_of(const X25519Point& public_key)
    {
        Wire::HelloMessage message;
        message.worker_key = to_wire(public_key);
        return frame_of(message);
    }

    /** @brief Runs the master's side of the example, which has been opened. */
    class Small_MasterHandshake : public ::testing::Test
    {
        protected:
            /** @brief Opens the master. */
            void SetUp() override
            {
                ASSERT_EQ(master_.open().state, HandshakeState::Open);
            }

            /** @brief Returns the HELLO of the example's worker. */
            static std::vector<std::byte> hello()
            {
                return hello_of(example_worker_key().public_half);
            }

            /** @brief Returns the values both ends of the example derive. */
            static LinkKeys keys()
            {
                const std::vector<std::uint8_t> secret = example_secret();
                return derive_link_keys(bytes_of(secret), example_shared_value(),
                                        example_worker_key().public_half,
                                        example_master_key().public_half);
            }

            /// @brief The cluster's secret, which the master borrows.
            const std::vector<std::uint8_t> secret_ = example_secret();

            /// @brief The side under test.
            MasterHandshake master_{bytes_of(secret_), always(example_master_key())};
    };
} // namespace

/** @brief Tests that a master sends nothing and draws no key before it has read a HELLO. */
TEST(Small_MasterHandshakeOpening, OpenRepliesNothingAndDrawsNoKey)
{
    int draws = 0;
    MasterHandshake master({},
                           [&draws]
                           {
                               ++draws;
                               return SushiRuntime::Result<HandshakeKey>(example_master_key());
                           });

    const HandshakeStep step = master.open();

    EXPECT_EQ(step.state, HandshakeState::Open);
    EXPECT_TRUE(step.reply.empty());
    EXPECT_EQ(draws, 0);
}

/** @brief Tests that a master without random numbers refuses the HELLO and says why. */
TEST(Small_MasterHandshakeOpening, TakeRefusesAHelloWithoutAKeyOfItsOwn)
{
    MasterHandshake master({}, never());
    ASSERT_EQ(master.open().state, HandshakeState::Open);

    const HandshakeStep step = deliver(master, hello_of(example_worker_key().public_half));

    EXPECT_EQ(step.state, HandshakeState::Refused);
    EXPECT_EQ(step.refusal.cause, PeerRefusalCause::NoKey);
    EXPECT_EQ(step.refusal.text, "no random numbers");
    EXPECT_TRUE(step.reply.empty());
}

/** @brief Tests that a whole HELLO is answered with the master's public key and proof. */
TEST_F(Small_MasterHandshake, TakeAnswersHelloWithTheMastersKeyAndProof)
{
    Wire::ChallengeMessage challenge;
    challenge.master_key = to_wire(example_master_key().public_half);
    challenge.master_proof = to_wire(keys().master_proof);

    const HandshakeStep step = deliver(master_, hello());

    EXPECT_EQ(step.state, HandshakeState::Open);
    EXPECT_EQ(step.reply, frame_of(challenge));
}

/** @brief Tests that a HELLO whose key gives zero for every private key is refused. */
TEST_F(Small_MasterHandshake, TakeRefusesAHelloWithAKeyOfSmallOrder)
{
    const HandshakeStep step = deliver(master_, hello_of(X25519Point{1}));

    EXPECT_EQ(step.state, HandshakeState::Refused);
    EXPECT_EQ(step.refusal.cause, PeerRefusalCause::NotAHandshake);
    EXPECT_FALSE(step.refusal.text.empty());
    EXPECT_TRUE(step.reply.empty());
}

/** @brief Tests that the master's own proof, sent back to it, is refused without an answer. */
TEST_F(Small_MasterHandshake, TakeRefusesItsOwnProofSentBack)
{
    ASSERT_EQ(deliver(master_, hello()).state, HandshakeState::Open);
    Wire::ProofMessage proof;
    proof.worker_proof = to_wire(keys().master_proof);

    const HandshakeStep step = deliver(master_, frame_of(proof));

    EXPECT_EQ(step.state, HandshakeState::Refused);
    EXPECT_EQ(step.refusal.cause, PeerRefusalCause::WrongProof);
    EXPECT_TRUE(step.reply.empty());
    EXPECT_FALSE(step.keys.has_value());
}

/** @brief Tests that a worker of another version is told the master's version. */
TEST_F(Small_MasterHandshake, TakeAnswersAnotherVersionWithReject)
{
    std::vector<std::byte> other_version;
    Wire::append_frame_header(Wire::FrameHeader{6, MessageType::Hello, 0, 32}, other_version);

    const HandshakeStep step = deliver(master_, other_version);

    EXPECT_EQ(step.state, HandshakeState::Refused);
    EXPECT_EQ(step.refusal.cause, PeerRefusalCause::VersionMismatch);
    EXPECT_EQ(step.refusal.peer_version, 6u);
    ASSERT_GT(step.reply.size(), Wire::K_FRAME_HEADER_BYTES);
    Wire::RejectMessage reject;
    ASSERT_TRUE(Wire::RejectMessage::decode(
                    {step.reply.data() + Wire::K_FRAME_HEADER_BYTES,
                     step.reply.size() - Wire::K_FRAME_HEADER_BYTES},
                    reject)
                    .ok());
    EXPECT_EQ(reject.reason, Wire::RejectReason::Version);
    EXPECT_EQ(reject.sender_version, Wire::K_PROTOCOL_VERSION);
}

namespace
{
    /** @brief Returns the header of a frame of this build's version. */
    std::vector<std::byte> header_of(MessageType type, std::uint32_t payload_length)
    {
        std::vector<std::byte> header;
        Wire::append_frame_header(
            Wire::FrameHeader{Wire::K_PROTOCOL_VERSION, type, 0, payload_length}, header);
        return header;
    }

    /** @brief Holds twelve bytes that open no handshake. */
    struct StrangeRow
    {
        const char* meaning;          /**< Names the case in a test report. */
        std::vector<std::byte> bytes; /**< The first twelve bytes of the connection. */
    };

    /** @brief Names a row by its meaning in a test report. */
    std::string name_of(const ::testing::TestParamInfo<StrangeRow>& info)
    {
        return info.param.meaning;
    }

    const StrangeRow K_STRANGE_OPENINGS[] = {
        {"AnotherProtocol", TestSupport::from_hex<std::byte>("474554202f20485454502f31")},
        {"AnotherMessage", header_of(MessageType::Proof, 32)},
        {"HelloOfAnotherLength", header_of(MessageType::Hello, Wire::K_MAX_FRAME_PAYLOAD)},
    };
} // namespace

/** @brief Runs a test once per opening that is no HELLO. */
class Small_MasterHandshakeStranger : public ::testing::TestWithParam<StrangeRow>
{
};

/** @brief Tests that an opening that is no HELLO is refused at its header, without an answer. */
TEST_P(Small_MasterHandshakeStranger, TakeRefusesTheHeaderOfAnythingButHello)
{
    const std::vector<std::uint8_t> secret = example_secret();
    MasterHandshake master(bytes_of(secret), always(example_master_key()));
    ASSERT_EQ(master.open().state, HandshakeState::Open);
    const std::vector<std::byte>& bytes = GetParam().bytes;
    ASSERT_EQ(master.wanted(), bytes.size());

    const HandshakeStep step = master.take({bytes.data(), bytes.size()});

    EXPECT_EQ(step.state, HandshakeState::Refused);
    EXPECT_EQ(step.refusal.cause, PeerRefusalCause::NotAHandshake);
    EXPECT_TRUE(step.reply.empty());
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_MasterHandshakeStranger,
                         ::testing::ValuesIn(K_STRANGE_OPENINGS), name_of);
