/**************************************************************************/
/* test_link_handshake.cpp                                                */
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
 * @file test_link_handshake.cpp
 * @brief Tests the two sides of a LinkHandshake against each other, in memory.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/link_handshake.hpp>
#include <SushiRuntime/link_security/master_handshake.hpp>
#include <SushiRuntime/link_security/worker_handshake.hpp>

#include "handshake_example.hpp"
#include "support/octet_text.hpp"
#include "whole_handshake.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::always;
using TestSupport::bytes_of;
using TestSupport::example_master_key;
using TestSupport::example_secret;
using TestSupport::example_worker_key;
using TestSupport::HandshakeOutcome;
using TestSupport::K_WHOLE_FRAMES;
using TestSupport::shake_hands;
using TestSupport::to_hex;

namespace
{
    /** @brief Runs a whole handshake between the example's key pairs under the given secrets. */
    HandshakeOutcome shake_with_secrets(const std::vector<std::uint8_t>& worker_secret,
                                        const std::vector<std::uint8_t>& master_secret,
                                        std::size_t piece = K_WHOLE_FRAMES)
    {
        WorkerHandshake worker(bytes_of(worker_secret), always(example_worker_key()));
        MasterHandshake master(bytes_of(master_secret), always(example_master_key()));
        return shake_hands(worker, master, piece);
    }
} // namespace

/** @brief Runs a test once per size of the reads both sides make. */
class Small_LinkHandshakeRead : public ::testing::TestWithParam<std::size_t>
{
};

/** @brief Tests that both sides of one secret prove it and hold each other's keys. */
TEST_P(Small_LinkHandshakeRead, TwoSidesWithOneSecretProveItAndShareTheirKeys)
{
    const HandshakeOutcome outcome =
        shake_with_secrets(example_secret(), example_secret(), GetParam());

    ASSERT_EQ(outcome.worker.state, HandshakeState::Proven);
    ASSERT_EQ(outcome.master.state, HandshakeState::Proven);
    ASSERT_TRUE(outcome.worker.keys.has_value());
    ASSERT_TRUE(outcome.master.keys.has_value());
    EXPECT_EQ(to_hex(outcome.worker.keys->send.bytes()),
              to_hex(outcome.master.keys->receive.bytes()));
    EXPECT_EQ(to_hex(outcome.worker.keys->receive.bytes()),
              to_hex(outcome.master.keys->send.bytes()));
    EXPECT_NE(to_hex(outcome.worker.keys->send.bytes()),
              to_hex(outcome.worker.keys->receive.bytes()));
}

INSTANTIATE_TEST_SUITE_P(Pieces, Small_LinkHandshakeRead,
                         ::testing::Values<std::size_t>(1, 5, K_WHOLE_FRAMES));

/** @brief Tests that two sides with no secret prove that and get no keys. */
TEST(Small_LinkHandshake, TwoSidesWithNoSecretProveThatAndGetNoKeys)
{
    const HandshakeOutcome outcome = shake_with_secrets({}, {});

    EXPECT_EQ(outcome.worker.state, HandshakeState::Proven);
    EXPECT_EQ(outcome.master.state, HandshakeState::Proven);
    EXPECT_FALSE(outcome.worker.keys.has_value());
    EXPECT_FALSE(outcome.master.keys.has_value());
}

/** @brief Tests that a worker with another secret stops at CHALLENGE and shows no proof. */
TEST(Small_LinkHandshake, AWorkerWithAnotherSecretStopsAtChallenge)
{
    std::vector<std::uint8_t> other = example_secret();
    other.back() ^= 0x01u;

    const HandshakeOutcome outcome = shake_with_secrets(other, example_secret());

    EXPECT_EQ(outcome.worker.state, HandshakeState::Refused);
    EXPECT_EQ(outcome.worker.refusal.cause, PeerRefusalCause::WrongProof);
    EXPECT_TRUE(outcome.worker.reply.empty());
    EXPECT_EQ(outcome.master.state, HandshakeState::Open);
}

/** @brief Tests that a worker with a secret refuses a master that has none. */
TEST(Small_LinkHandshake, AWorkerWithASecretRefusesAMasterWithNone)
{
    const HandshakeOutcome outcome = shake_with_secrets(example_secret(), {});

    EXPECT_EQ(outcome.worker.state, HandshakeState::Refused);
    EXPECT_EQ(outcome.worker.refusal.cause, PeerRefusalCause::WrongProof);
}

/** @brief Tests that two connections under one secret, whose sides draw their keys, share none. */
TEST(Medium_LinkHandshake, TwoConnectionsUnderOneSecretShareNoKey)
{
    const std::vector<std::uint8_t> secret = example_secret();
    WorkerHandshake first_worker(bytes_of(secret));
    MasterHandshake first_master(bytes_of(secret));
    WorkerHandshake second_worker(bytes_of(secret));
    MasterHandshake second_master(bytes_of(secret));

    const HandshakeOutcome first = shake_hands(first_worker, first_master);
    const HandshakeOutcome second = shake_hands(second_worker, second_master);

    ASSERT_TRUE(first.worker.keys.has_value());
    ASSERT_TRUE(second.worker.keys.has_value());
    EXPECT_NE(to_hex(first.worker.keys->send.bytes()), to_hex(second.worker.keys->send.bytes()));
    EXPECT_NE(to_hex(first.worker.keys->receive.bytes()),
              to_hex(second.worker.keys->receive.bytes()));
}
