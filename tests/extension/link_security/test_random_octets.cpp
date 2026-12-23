/**************************************************************************/
/* test_random_octets.cpp                                                 */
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
 * @file test_random_octets.cpp
 * @brief Tests draw_random_octets(): it fills the whole range and does not repeat.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/random_octets.hpp>

using namespace SushiRuntime::Distributed;

/** @brief Tests that two draws give different octets. */
TEST(Medium_RandomOctets, DrawRandomOctetsDoesNotRepeat)
{
    std::vector<std::uint8_t> first(32);
    std::vector<std::uint8_t> second(32);

    ASSERT_TRUE(draw_random_octets({first.data(), first.size()}).has_value());
    ASSERT_TRUE(draw_random_octets({second.data(), second.size()}).has_value());

    EXPECT_NE(first, second);
}

/** @brief Tests that a length which is no multiple of a draw is filled to its last octet. */
TEST(Medium_RandomOctets, DrawRandomOctetsFillsTheEndOfAnOddLength)
{
    std::vector<std::uint8_t> octets(39);

    ASSERT_TRUE(draw_random_octets({octets.data(), octets.size()}).has_value());

    const std::vector<std::uint8_t> end(octets.end() - 3, octets.end());
    EXPECT_NE(end, std::vector<std::uint8_t>(3));
}
