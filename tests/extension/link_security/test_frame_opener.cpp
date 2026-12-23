/**************************************************************************/
/* test_frame_opener.cpp                                                  */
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
 * @file test_frame_opener.cpp
 * @brief Tests FrameOpener: it opens what a FrameSealer sealed, in that order and unchanged.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/frame_opener.hpp>
#include <SushiRuntime/link_security/frame_sealer.hpp>

#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::array_from_hex;
using TestSupport::counting;

namespace
{
    /** @brief Returns the key both ends of the tests hold. */
    CipherKey shared_key()
    {
        return CipherKey(array_from_hex<32>("01"));
    }

    /** @brief Holds a frame on its way from the sealer to the opener. */
    struct SealedFrame
    {
        std::vector<std::byte> header;  /**< The bytes that stay readable. */
        std::vector<std::byte> payload; /**< The encrypted payload. */
        CipherTag tag;                  /**< The tag behind it. */
    };

    /** @brief Returns the next frame of a sealer; its payload opens with @p first. */
    SealedFrame seal_next(FrameSealer& sealer, std::uint8_t first)
    {
        SealedFrame frame{counting<std::byte>(0x00, 12), counting<std::byte>(first, 40), {}};
        frame.tag = sealer.seal({frame.header.data(), frame.header.size()},
                                {frame.payload.data(), frame.payload.size()});
        return frame;
    }

    /** @brief Opens a copy of a frame and returns whether that worked. */
    bool opens(FrameOpener& opener, SealedFrame frame)
    {
        return opener.open({frame.header.data(), frame.header.size()},
                           {frame.payload.data(), frame.payload.size()}, frame.tag);
    }
} // namespace

/** @brief Tests that frames opened in the order they were sealed hold their payloads. */
TEST(Small_FrameOpener, OpenReturnsThePayloadsInTheOrderTheyWereSealed)
{
    FrameSealer sealer(shared_key());
    FrameOpener opener(shared_key());
    SealedFrame first = seal_next(sealer, 0x10);
    SealedFrame second = seal_next(sealer, 0x50);

    ASSERT_TRUE(opener.open({first.header.data(), first.header.size()},
                            {first.payload.data(), first.payload.size()}, first.tag));
    ASSERT_TRUE(opener.open({second.header.data(), second.header.size()},
                            {second.payload.data(), second.payload.size()}, second.tag));

    EXPECT_EQ(first.payload, counting<std::byte>(0x10, 40));
    EXPECT_EQ(second.payload, counting<std::byte>(0x50, 40));
}

/** @brief Tests that a frame whose header changed on its way does not open. */
TEST(Small_FrameOpener, OpenRefusesAChangedHeader)
{
    FrameSealer sealer(shared_key());
    FrameOpener opener(shared_key());
    SealedFrame frame = seal_next(sealer, 0x10);
    frame.header[7] ^= std::byte{0x01};

    EXPECT_FALSE(opens(opener, frame));
}

/** @brief Tests that a frame whose payload changed on its way does not open. */
TEST(Small_FrameOpener, OpenRefusesAChangedPayload)
{
    FrameSealer sealer(shared_key());
    FrameOpener opener(shared_key());
    SealedFrame frame = seal_next(sealer, 0x10);
    frame.payload[0] ^= std::byte{0x01};

    EXPECT_FALSE(opens(opener, frame));
}

/** @brief Tests that the frame behind a dropped one does not open. */
TEST(Small_FrameOpener, OpenRefusesTheFrameBehindADroppedOne)
{
    FrameSealer sealer(shared_key());
    FrameOpener opener(shared_key());
    static_cast<void>(seal_next(sealer, 0x10));
    const SealedFrame second = seal_next(sealer, 0x50);

    EXPECT_FALSE(opens(opener, second));
}

/** @brief Tests that a frame that arrives a second time does not open. */
TEST(Small_FrameOpener, OpenRefusesARepeatedFrame)
{
    FrameSealer sealer(shared_key());
    FrameOpener opener(shared_key());
    const SealedFrame frame = seal_next(sealer, 0x10);
    ASSERT_TRUE(opens(opener, frame));

    EXPECT_FALSE(opens(opener, frame));
}

/** @brief Tests that a frame sealed under the key of the other direction does not open. */
TEST(Small_FrameOpener, OpenRefusesAFrameOfAnotherKey)
{
    FrameSealer sealer(CipherKey(array_from_hex<32>("02")));
    FrameOpener opener(shared_key());

    EXPECT_FALSE(opens(opener, seal_next(sealer, 0x10)));
}
