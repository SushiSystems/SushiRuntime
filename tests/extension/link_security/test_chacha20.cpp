/**************************************************************************/
/* test_chacha20.cpp                                                      */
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
 * @file test_chacha20.cpp
 * @brief Tests chacha20_block() and apply_chacha20() against RFC 8439 and against each other.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/chacha20.hpp>

#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::array_from_hex;
using TestSupport::to_hex;

namespace
{
    /** @brief Holds the key of the RFC's examples: the octets 0 to 31. */
    constexpr const char* K_KEY =
        "000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f";

    /** @brief Holds the nonce of the RFC's encryption example. */
    constexpr const char* K_NONCE = "000000000000004a00000000";

    /** @brief Returns the cipher key the examples use. */
    CipherKey example_key()
    {
        return CipherKey(array_from_hex<32>(K_KEY));
    }

    /** @brief Returns a text as the bytes of a message. */
    std::vector<std::byte> message_of(std::string_view text)
    {
        std::vector<std::byte> message(text.size());
        std::transform(text.begin(), text.end(), message.begin(),
                       [](char letter)
                       {
                           return static_cast<std::byte>(letter);
                       });
        return message;
    }

    /** @brief Returns the first bytes of the key stream, one block at a time. */
    std::vector<std::byte> key_stream(std::uint32_t counter, std::size_t size)
    {
        std::vector<std::byte> stream;
        while (stream.size() < size)
        {
            const ChaCha20Block block =
                chacha20_block(example_key(), array_from_hex<12>(K_NONCE), counter++);
            for (const std::uint8_t octet : block.bytes())
                stream.push_back(static_cast<std::byte>(octet));
        }
        stream.resize(size);
        return stream;
    }
} // namespace

/** @brief Tests a block of the key stream against RFC 8439, section 2.3.2. */
TEST(Small_ChaCha20, ChaCha20BlockReturnsThePublishedBlock)
{
    const ChaCha20Block block =
        chacha20_block(example_key(), array_from_hex<12>("000000090000004a00000000"), 1);

    EXPECT_EQ(to_hex(block.bytes()),
              "10f1e7e4d13b5915500fdd1fa32071c4c7d1f4c733c068030422aa9ac3d46c4e"
              "d2826446079faa0914c2d705d98b02a2b5129cd1de164eb9cbd083e8a2503c4e");
}

/** @brief Tests the encryption of a text against RFC 8439, section 2.4.2. */
TEST(Small_ChaCha20, ApplyChaCha20ReturnsThePublishedCipherText)
{
    std::vector<std::byte> message =
        message_of("Ladies and Gentlemen of the class of '99: If I could offer you only one tip "
                   "for the future, sunscreen would be it.");

    apply_chacha20(example_key(), array_from_hex<12>(K_NONCE), 1,
                   {message.data(), message.size()});

    EXPECT_EQ(to_hex(message),
              "6e2e359a2568f98041ba0728dd0d6981e97e7aec1d4360c20a27afccfd9fae0b"
              "f91b65c5524733ab8f593dabcd62b3571639d624e65152ab8f530c359f0861d8"
              "07ca0dbf500d6a6156a38e088a22b65e52bc514d16ccf806818ce91ab7793736"
              "5af90bbf74a35be6b40b8eedf2785e42874d");
}

/** @brief Runs a test once per message size around the edges of a block and of eight blocks. */
class Small_ChaCha20Size : public ::testing::TestWithParam<std::size_t>
{
};

/** @brief Tests that a message of zeros becomes the key stream, whatever its size. */
TEST_P(Small_ChaCha20Size, ApplyChaCha20XorsWithTheBlocksInOrder)
{
    std::vector<std::byte> message(GetParam());

    apply_chacha20(example_key(), array_from_hex<12>(K_NONCE), 7,
                   {message.data(), message.size()});

    EXPECT_EQ(to_hex(message), to_hex(key_stream(7, message.size())));
}

INSTANTIATE_TEST_SUITE_P(Sizes, Small_ChaCha20Size,
                         ::testing::Values<std::size_t>(0, 1, 63, 64, 65, 127, 128, 129, 255, 256,
                                                        257, 511, 512, 513, 1000));
