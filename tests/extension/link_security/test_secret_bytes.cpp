/**************************************************************************/
/* test_secret_bytes.cpp                                                  */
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
 * @file test_secret_bytes.cpp
 * @brief Tests secret_bytes: the comparison in constant time and the wipe.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/secret_bytes.hpp>

#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::bytes_of;
using TestSupport::counting;

namespace
{
    /** @brief Counts the bytes of the ranges the tests compare. */
    constexpr std::size_t K_BYTES = 32;
} // namespace

/** @brief Tests that two ranges with the same bytes are equal. */
TEST(Small_SecretBytes, EqualInConstantTimeAcceptsEqualRanges)
{
    EXPECT_TRUE(equal_in_constant_time(bytes_of(counting(1, K_BYTES)),
                                       bytes_of(counting(1, K_BYTES))));
}

/** @brief Tests that the beginning of a range is not equal to the range. */
TEST(Small_SecretBytes, EqualInConstantTimeRefusesRangesOfDifferentLengths)
{
    EXPECT_FALSE(equal_in_constant_time(bytes_of(counting(1, K_BYTES)),
                                        bytes_of(counting(1, K_BYTES - 1))));
}

/** @brief Tests that two ranges of no bytes are equal. */
TEST(Small_SecretBytes, EqualInConstantTimeAcceptsTwoEmptyRanges)
{
    EXPECT_TRUE(equal_in_constant_time({}, {}));
}

/** @brief Runs a test once per byte position of a range. */
class Small_SecretBytesPosition : public ::testing::TestWithParam<std::size_t>
{
};

/** @brief Tests that the comparison sees a change of one bit in the given byte. */
TEST_P(Small_SecretBytesPosition, EqualInConstantTimeSeesTheByte)
{
    const std::vector<std::uint8_t> bytes = counting(1, K_BYTES);
    std::vector<std::uint8_t> altered = bytes;
    altered[GetParam()] ^= 0x01u;

    EXPECT_FALSE(equal_in_constant_time(bytes_of(bytes), bytes_of(altered)));
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_SecretBytesPosition,
                         ::testing::Range<std::size_t>(0, K_BYTES));

/** @brief Tests that a wipe zeroes the bytes it was given and none behind them. */
TEST(Small_SecretBytes, WipeBytesZeroesTheBytesAndStopsAtTheirEnd)
{
    std::vector<std::uint8_t> bytes = counting(1, 5);

    wipe_bytes(bytes.data(), 3);

    EXPECT_EQ(bytes, (std::vector<std::uint8_t>{0, 0, 0, 4, 5}));
}
