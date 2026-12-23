/**************************************************************************/
/* test_handshake_key.cpp                                                 */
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
 * @file test_handshake_key.cpp
 * @brief Tests draw_handshake_key(): another pair at every call, whose halves belong together.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/handshake_key.hpp>

using namespace SushiRuntime::Distributed;

/** @brief Tests that two calls give two key pairs. */
TEST(Medium_HandshakeKey, DrawHandshakeKeyDoesNotRepeat)
{
    const HandshakeKey first = draw_handshake_key().value();
    const HandshakeKey second = draw_handshake_key().value();

    EXPECT_NE(first.public_half, second.public_half);
}

/** @brief Tests that the public half is the one its private half gives. */
TEST(Medium_HandshakeKey, DrawHandshakeKeyPairsTheTwoHalves)
{
    const HandshakeKey key = draw_handshake_key().value();

    EXPECT_EQ(key.public_half, x25519_public_key(key.private_half));
}
