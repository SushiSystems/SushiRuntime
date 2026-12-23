/**************************************************************************/
/* test_frame_encoder.cpp                                                 */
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
 * @file test_frame_encoder.cpp
 * @brief Tests FrameEncoder: the bytes of a frame with keys and without.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/frame_encoder.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::array_from_hex;
using TestSupport::counting;

namespace
{
    /** @brief Returns a BUFFER_CHUNK frame of 20 payload bytes with its flag set. */
    OutboundFrame example_frame()
    {
        OutboundFrame frame;
        frame.type = MessageType::BufferChunk;
        frame.flags = Wire::K_FRAME_FLAG_LAST_CHUNK;
        frame.payload = counting<std::byte>(0x30, 20);
        return frame;
    }

    /** @brief Returns the 12 bytes of the example's header. */
    std::vector<std::byte> example_header()
    {
        std::vector<std::byte> header;
        Wire::append_frame_header(
            Wire::FrameHeader{Wire::K_PROTOCOL_VERSION, MessageType::BufferChunk,
                              Wire::K_FRAME_FLAG_LAST_CHUNK, 20},
            header);
        return header;
    }
} // namespace

/** @brief Tests that a connection without keys sends the payload as it is. */
TEST(Small_FrameEncoder, EncodeWithoutKeysLeavesThePayloadAsItIs)
{
    FrameEncoder encoder{std::nullopt};
    OutboundFrame frame = example_frame();
    std::vector<std::byte> header;

    encoder.encode(frame, header);

    EXPECT_EQ(header, example_header());
    EXPECT_EQ(frame.payload, example_frame().payload);
}

/** @brief Tests that a sealed frame has its header readable and a tag its length leaves out. */
TEST(Small_FrameEncoder, EncodeWithKeysAppendsATagTheHeaderDoesNotCount)
{
    FrameEncoder encoder{DirectionKeys{CipherKey(array_from_hex<32>("01")),
                                       CipherKey(array_from_hex<32>("02"))}};
    OutboundFrame frame = example_frame();
    std::vector<std::byte> header = counting<std::byte>(0x00, 3);

    encoder.encode(frame, header);

    EXPECT_EQ(header, example_header());
    ASSERT_EQ(frame.payload.size(), 36u);
    EXPECT_NE(std::vector<std::byte>(frame.payload.begin(), frame.payload.begin() + 20),
              example_frame().payload);
}
