/**************************************************************************/
/* test_octet_conversion.cpp                                              */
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
 * @file test_octet_conversion.cpp
 * @brief Tests to_wire() and to_octets(): a nonce or a proof keeps every byte and its place.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <array>
#include <cstddef>
#include <cstdint>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/octet_conversion.hpp>

using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Holds octets of both ends of the range and of its middle. */
    constexpr std::array<std::uint8_t, 4> K_OCTETS{0x00, 0x7F, 0x80, 0xFF};

    /** @brief Holds the same values as a frame carries them. */
    constexpr std::array<std::byte, 4> K_BYTES{std::byte{0x00}, std::byte{0x7F}, std::byte{0x80},
                                               std::byte{0xFF}};
} // namespace

/** @brief Tests that a frame carries each octet unchanged and in its place. */
TEST(Small_OctetConversion, AFrameCarriesEachOctetInItsPlace)
{
    EXPECT_EQ(to_wire(K_OCTETS), K_BYTES);
}

/** @brief Tests that a hash takes each byte of a frame unchanged and in its place. */
TEST(Small_OctetConversion, AHashTakesEachByteOfAFrameInItsPlace)
{
    EXPECT_EQ(to_octets(K_BYTES), K_OCTETS);
}
