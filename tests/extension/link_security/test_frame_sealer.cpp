/**************************************************************************/
/* test_frame_sealer.cpp                                                  */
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
 * @file test_frame_sealer.cpp
 * @brief Tests FrameSealer: the bytes of its first two frames.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/frame_sealer.hpp>

#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::array_from_hex;
using TestSupport::counting;
using TestSupport::to_hex;

/**
 * @brief Tests that two equal frames are sealed under the numbers 0 and 1.
 *
 * The expected bytes come from a Python model of RFC 8439 with the number in the last eight
 * bytes of the nonce, lowest byte first.
 */
TEST(Small_FrameSealer, SealNumbersTheFramesInTheOrderItGetsThem)
{
    FrameSealer sealer{CipherKey(
        array_from_hex<32>("404142434445464748494a4b4c4d4e4f505152535455565758595a5b5c5d5e5f"))};
    const std::vector<std::byte> header = counting<std::byte>(0x00, 12);
    std::vector<std::byte> first = counting<std::byte>(0xa0, 16);
    std::vector<std::byte> second = first;

    const CipherTag first_tag =
        sealer.seal({header.data(), header.size()}, {first.data(), first.size()});
    const CipherTag second_tag =
        sealer.seal({header.data(), header.size()}, {second.data(), second.size()});

    EXPECT_EQ(to_hex(first), "26bf942140f401e97db4befe59f254c5");
    EXPECT_EQ(to_hex(first_tag), "8a5ba3f7a839867a5c914bea29990d13");
    EXPECT_EQ(to_hex(second), "59de9d8c2ebe63226d6966818968d569");
    EXPECT_EQ(to_hex(second_tag), "6526d77ab846ab648bf5d1a762d10089");
}
