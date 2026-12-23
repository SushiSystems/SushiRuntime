/**************************************************************************/
/* test_secret_array.cpp                                                  */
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
 * @file test_secret_array.cpp
 * @brief Tests SecretArray: it holds a copy of its bytes and leaves zeros behind.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <array>
#include <cstddef>
#include <cstdint>
#include <new>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/secret_array.hpp>

#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::to_hex;

namespace
{
    /** @brief Holds the secret of every test in this file. */
    constexpr std::array<std::uint8_t, 4> K_SECRET{0x01, 0x7F, 0x80, 0xFF};
} // namespace

/** @brief Tests that an array built from bytes returns those bytes. */
TEST(Small_SecretArray, ASecretArrayHoldsTheBytesItWasBuiltFrom)
{
    const SecretArray<4> secret(K_SECRET);

    EXPECT_EQ(to_hex(secret.bytes()), "017f80ff");
}

/** @brief Tests that an array built from nothing holds zeros. */
TEST(Small_SecretArray, ASecretArrayBuiltFromNothingHoldsZeros)
{
    const SecretArray<4> secret;

    EXPECT_EQ(to_hex(secret.bytes()), "00000000");
}

/** @brief Tests that the storage of a destroyed array holds zeros. */
TEST(Small_SecretArray, ADestroyedSecretArrayLeavesZeros)
{
    using Secret = SecretArray<4>;
    alignas(Secret) std::array<unsigned char, sizeof(Secret)> storage{};
    Secret* const secret = new (storage.data()) Secret(K_SECRET);

    secret->~Secret();

    EXPECT_EQ(to_hex(storage), "00000000");
}
