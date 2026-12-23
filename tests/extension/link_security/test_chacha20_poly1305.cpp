/**************************************************************************/
/* test_chacha20_poly1305.cpp                                             */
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
 * @file test_chacha20_poly1305.cpp
 * @brief Tests seal_in_place() and open_in_place() against RFC 8439 and against changed bytes.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/chacha20_poly1305.hpp>

#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::array_from_hex;
using TestSupport::from_hex;
using TestSupport::to_hex;

namespace
{
    /** @brief Holds the key of RFC 8439, section 2.8.2. */
    constexpr const char* K_KEY =
        "808182838485868788898a8b8c8d8e8f909192939495969798999a9b9c9d9e9f";

    /** @brief Holds the nonce of the example. */
    constexpr const char* K_NONCE = "070000004041424344454647";

    /** @brief Holds the additional data of the example. */
    constexpr const char* K_READABLE = "50515253c0c1c2c3c4c5c6c7";

    /** @brief Holds the plain text: "Ladies and Gentlemen of the class of '99: ...". */
    constexpr const char* K_MESSAGE =
        "4c616469657320616e642047656e746c656d656e206f662074686520636c6173"
        "73206f66202739393a204966204920636f756c64206f6666657220796f75206f"
        "6e6c79206f6e652074697020666f7220746865206675747572652c2073756e73"
        "637265656e20776f756c642062652069742e";

    /** @brief Holds the cipher text the RFC gives. */
    constexpr const char* K_SEALED =
        "d31a8d34648e60db7b86afbc53ef7ec2a4aded51296e08fea9e2b5a736ee62d6"
        "3dbea45e8ca9671282fafb69da92728b1a71de0a9e060b2905d6a5b67ecd3b36"
        "92ddbd7f2d778b8c9803aee328091b58fab324e4fad675945585808b4831d7bc"
        "3ff4def08e4b7a9de576d26586cec64b6116";

    /** @brief Holds the tag the RFC gives. */
    constexpr const char* K_TAG = "1ae10b594f09e26a7e902ecbd0600691";

    /** @brief Opens the example, with whatever a test changed in it. */
    struct Opening
    {
        /** @brief Holds the additional data. */
        std::vector<std::byte> readable = from_hex<std::byte>(K_READABLE);

        /** @brief Holds the cipher text, then what open_in_place() left. */
        std::vector<std::byte> message = from_hex<std::byte>(K_SEALED);

        /** @brief Holds the nonce. */
        CipherNonce nonce = array_from_hex<12>(K_NONCE);

        /** @brief Holds the tag. */
        CipherTag tag = array_from_hex<16>(K_TAG);

        /** @brief Returns what open_in_place() returns for these values. */
        [[nodiscard]] bool succeeds()
        {
            return open_in_place(CipherKey(array_from_hex<32>(K_KEY)), nonce,
                                 {readable.data(), readable.size()},
                                 {message.data(), message.size()}, tag);
        }
    };
} // namespace

/** @brief Tests that sealing the example gives the published cipher text and tag. */
TEST(Small_ChaCha20Poly1305, SealInPlaceReturnsThePublishedValues)
{
    const std::vector<std::byte> readable = from_hex<std::byte>(K_READABLE);
    std::vector<std::byte> message = from_hex<std::byte>(K_MESSAGE);

    const CipherTag tag =
        seal_in_place(CipherKey(array_from_hex<32>(K_KEY)), array_from_hex<12>(K_NONCE),
                      {readable.data(), readable.size()}, {message.data(), message.size()});

    EXPECT_EQ(to_hex(message), K_SEALED);
    EXPECT_EQ(to_hex(tag), K_TAG);
}

/** @brief Tests that opening the example gives the published plain text. */
TEST(Small_ChaCha20Poly1305, OpenInPlaceReturnsThePublishedMessage)
{
    Opening example;

    ASSERT_TRUE(example.succeeds());
    EXPECT_EQ(to_hex(example.message), K_MESSAGE);
}

/** @brief Tests that a changed tag is refused and the message is left as it was. */
TEST(Small_ChaCha20Poly1305, OpenInPlaceLeavesAMessageWithAChangedTagAsItWas)
{
    Opening example;
    example.tag[0] ^= 0x01u;

    EXPECT_FALSE(example.succeeds());
    EXPECT_EQ(to_hex(example.message), K_SEALED);
}

/** @brief Tests that one changed bit of the message is refused. */
TEST(Small_ChaCha20Poly1305, OpenInPlaceRefusesAChangedMessage)
{
    Opening example;
    example.message.back() ^= std::byte{0x80};

    EXPECT_FALSE(example.succeeds());
}

/** @brief Tests that one changed bit of the readable bytes is refused. */
TEST(Small_ChaCha20Poly1305, OpenInPlaceRefusesChangedReadableBytes)
{
    Opening example;
    example.readable.front() ^= std::byte{0x01};

    EXPECT_FALSE(example.succeeds());
}

/** @brief Tests that a message sealed under another nonce is refused. */
TEST(Small_ChaCha20Poly1305, OpenInPlaceRefusesAnotherNonce)
{
    Opening example;
    example.nonce.back() ^= 0x01u;

    EXPECT_FALSE(example.succeeds());
}

/** @brief Tests that a byte moved from the readable bytes to the message is refused. */
TEST(Small_ChaCha20Poly1305, OpenInPlaceRefusesAMovedBoundary)
{
    Opening example;
    example.message.insert(example.message.begin(), example.readable.back());
    example.readable.pop_back();

    EXPECT_FALSE(example.succeeds());
}
