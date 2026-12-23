/**************************************************************************/
/* test_handshake_messages.cpp                                            */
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
 * @file test_handshake_messages.cpp
 * @brief Tests HELLO, CHALLENGE and PROOF: their bytes and the one length each has.
 * @see tests/extension/wire/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/wire/handshake_messages.hpp>
#include <SushiRuntime/wire/wire_codec.hpp>

#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed::Wire;
using TestSupport::from_hex;
using TestSupport::to_hex;

namespace
{
    /** @brief Names a run of wire bytes. */
    using Bytes = std::vector<std::byte>;

    /** @brief Holds the bytes 00 to 1F. */
    constexpr const char* K_FIRST_RUN =
        "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";

    /** @brief Holds the bytes 20 to 3F. */
    constexpr const char* K_SECOND_RUN =
        "202122232425262728292a2b2c2d2e2f303132333435363738393a3b3c3d3e3f";

    /** @brief Returns the 32 bytes a run of digits names. */
    std::array<std::byte, 32> field_of(const char* digits)
    {
        const Bytes bytes = from_hex<std::byte>(digits);
        std::array<std::byte, 32> field{};
        std::copy(bytes.begin(), bytes.end(), field.begin());
        return field;
    }

    /** @brief Returns the encoded payload of a message, or records a failure. */
    template <typename Message>
    Bytes encoded(const Message& message)
    {
        Bytes payload;
        EXPECT_EQ(message.encode(payload), CodecStatus::Ok);
        return payload;
    }

    /** @brief Decodes the first @p size bytes of a long enough payload of zeros. */
    template <typename Message>
    CodecStatus status_of_length(std::size_t size)
    {
        const Bytes payload(size);
        Message message;
        return Message::decode({payload.data(), payload.size()}, message).status;
    }
} // namespace

/** @brief Tests that a HELLO is the worker's public key. */
TEST(Small_HandshakeMessages, HelloIsTheWorkersKey)
{
    HelloMessage message;
    message.worker_key = field_of(K_FIRST_RUN);

    const Bytes payload = encoded(message);
    HelloMessage decoded;

    EXPECT_EQ(to_hex(payload), K_FIRST_RUN);
    ASSERT_TRUE(HelloMessage::decode({payload.data(), payload.size()}, decoded).ok());
    EXPECT_EQ(decoded.worker_key, message.worker_key);
}

/** @brief Tests that a CHALLENGE is the master's public key, then its proof. */
TEST(Small_HandshakeMessages, ChallengeIsTheMastersKeyThenItsProof)
{
    ChallengeMessage message;
    message.master_key = field_of(K_FIRST_RUN);
    message.master_proof = field_of(K_SECOND_RUN);

    const Bytes payload = encoded(message);
    ChallengeMessage decoded;

    EXPECT_EQ(to_hex(payload), std::string(K_FIRST_RUN) + K_SECOND_RUN);
    ASSERT_TRUE(ChallengeMessage::decode({payload.data(), payload.size()}, decoded).ok());
    EXPECT_EQ(decoded.master_key, message.master_key);
    EXPECT_EQ(decoded.master_proof, message.master_proof);
}

/** @brief Tests that a PROOF is the worker's proof. */
TEST(Small_HandshakeMessages, ProofIsTheWorkersProof)
{
    ProofMessage message;
    message.worker_proof = field_of(K_SECOND_RUN);

    const Bytes payload = encoded(message);
    ProofMessage decoded;

    EXPECT_EQ(to_hex(payload), K_SECOND_RUN);
    ASSERT_TRUE(ProofMessage::decode({payload.data(), payload.size()}, decoded).ok());
    EXPECT_EQ(decoded.worker_proof, message.worker_proof);
}

/** @brief Runs a test once per message of the handshake. */
template <typename Message>
class Small_HandshakeMessageLength : public ::testing::Test
{
};

/** @brief Names the messages that have one length. */
using FixedMessages = ::testing::Types<HelloMessage, ChallengeMessage, ProofMessage>;

TYPED_TEST_SUITE(Small_HandshakeMessageLength, FixedMessages, );

/** @brief Tests that a payload one byte short or long of the message's length is refused. */
TYPED_TEST(Small_HandshakeMessageLength, DecodeTakesOneLengthOnly)
{
    constexpr std::size_t length = TypeParam::K_PAYLOAD_BYTES;

    EXPECT_EQ(status_of_length<TypeParam>(length - 1), CodecStatus::Truncated);
    EXPECT_EQ(status_of_length<TypeParam>(length), CodecStatus::Ok);
    EXPECT_EQ(status_of_length<TypeParam>(length + 1), CodecStatus::TrailingBytes);
}
