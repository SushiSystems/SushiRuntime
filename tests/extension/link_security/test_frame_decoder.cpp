/**************************************************************************/
/* test_frame_decoder.cpp                                                 */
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
 * @file test_frame_decoder.cpp
 * @brief Tests FrameDecoder against the FrameEncoder of the other end.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/frame_decoder.hpp>
#include <SushiRuntime/link_security/frame_encoder.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::array_from_hex;
using TestSupport::counting;
using TestSupport::from_hex;

namespace
{
    /** @brief Returns the keys of the end that sends. */
    DirectionKeys sender_keys()
    {
        return DirectionKeys{CipherKey(array_from_hex<32>("01")),
                             CipherKey(array_from_hex<32>("02"))};
    }

    /** @brief Returns the keys of the end that receives. */
    DirectionKeys receiver_keys()
    {
        return DirectionKeys{sender_keys().receive, sender_keys().send};
    }

    /** @brief Holds a frame as it crosses the connection. */
    struct SentFrame
    {
        std::vector<std::byte> header; /**< The 12 bytes of the header. */
        std::vector<std::byte> body;   /**< The payload and its tag. */
    };

    /** @brief Returns a TASK_RESULT frame of @p size payload bytes as an encoder sends it. */
    SentFrame send_frame(FrameEncoder& encoder, std::size_t size)
    {
        OutboundFrame frame;
        frame.type = MessageType::TaskResult;
        frame.payload = counting<std::byte>(0x30, size);
        SentFrame sent;
        encoder.encode(frame, sent.header);
        sent.body = frame.payload;
        return sent;
    }

    /** @brief Runs a decoder over whole frames. */
    class Small_FrameDecoder : public ::testing::Test
    {
        protected:
            /** @brief Takes a frame and returns its payload, or records a failure. */
            static std::vector<std::byte> receive(FrameDecoder& decoder, SentFrame frame)
            {
                EXPECT_FALSE(
                    decoder.take_header({frame.header.data(), frame.header.size()}).has_value());
                EXPECT_EQ(decoder.body_bytes(), frame.body.size());
                EXPECT_FALSE(
                    decoder.take_body({frame.body.data(), frame.body.size()}).has_value());
                frame.body.resize(decoder.header().payload_length);
                return frame.body;
            }
    };
} // namespace

/** @brief Tests that sealed frames come out with their payloads, an empty one included. */
TEST_F(Small_FrameDecoder, ASealedFrameComesOutWithItsPayload)
{
    FrameEncoder encoder{sender_keys()};
    FrameDecoder decoder{receiver_keys()};

    EXPECT_EQ(receive(decoder, send_frame(encoder, 100)), counting<std::byte>(0x30, 100));
    EXPECT_EQ(receive(decoder, send_frame(encoder, 0)), std::vector<std::byte>());
    EXPECT_EQ(receive(decoder, send_frame(encoder, 7)), counting<std::byte>(0x30, 7));
}

/** @brief Tests that a frame without keys comes out as it was sent, with no tag behind it. */
TEST_F(Small_FrameDecoder, AFrameWithoutKeysComesOutAsItWasSent)
{
    FrameEncoder encoder{std::nullopt};
    FrameDecoder decoder{std::nullopt};

    EXPECT_EQ(receive(decoder, send_frame(encoder, 100)), counting<std::byte>(0x30, 100));
}

/** @brief Tests that a header the protocol does not have ends the connection. */
TEST_F(Small_FrameDecoder, TakeHeaderRefusesBytesThatOpenNoFrame)
{
    FrameDecoder decoder{receiver_keys()};
    const std::vector<std::byte> bytes = from_hex<std::byte>("474554202f20485454502f31");

    const std::optional<PeerLoss> loss = decoder.take_header({bytes.data(), bytes.size()});

    ASSERT_TRUE(loss.has_value());
    EXPECT_EQ(loss->cause, PeerLossCause::MalformedFrame);
}

/** @brief Tests that a payload that changed on its way ends the connection. */
TEST_F(Small_FrameDecoder, TakeBodyRefusesAChangedPayload)
{
    FrameEncoder encoder{sender_keys()};
    FrameDecoder decoder{receiver_keys()};
    SentFrame frame = send_frame(encoder, 100);
    frame.body[50] ^= std::byte{0x01};
    ASSERT_FALSE(decoder.take_header({frame.header.data(), frame.header.size()}).has_value());

    const std::optional<PeerLoss> loss =
        decoder.take_body({frame.body.data(), frame.body.size()});

    ASSERT_TRUE(loss.has_value());
    EXPECT_EQ(loss->cause, PeerLossCause::BadSeal);
}

/** @brief Tests that a flag set on its way ends the connection, although the header is valid. */
TEST_F(Small_FrameDecoder, TakeBodyRefusesAChangedHeader)
{
    FrameEncoder encoder{sender_keys()};
    FrameDecoder decoder{receiver_keys()};
    SentFrame frame = send_frame(encoder, 100);
    constexpr std::size_t type_offset = 6;
    frame.header[type_offset] = static_cast<std::byte>(MessageType::TaskAccepted);
    ASSERT_FALSE(decoder.take_header({frame.header.data(), frame.header.size()}).has_value());

    const std::optional<PeerLoss> loss =
        decoder.take_body({frame.body.data(), frame.body.size()});

    ASSERT_TRUE(loss.has_value());
    EXPECT_EQ(loss->cause, PeerLossCause::BadSeal);
}
