/**************************************************************************/
/* worker_handshake.cpp                                                   */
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
 * @file worker_handshake.cpp
 * @brief Implements the worker's part of the handshake.
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#include <SushiRuntime/link_security/worker_handshake.hpp>

#include <optional>
#include <utility>

#include <SushiRuntime/wire/handshake_messages.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

#include <SushiRuntime/link_security/link_keys.hpp>
#include <SushiRuntime/link_security/octet_conversion.hpp>
#include <SushiRuntime/link_security/secret_bytes.hpp>
#include <SushiRuntime/link_security/x25519.hpp>

#include "handshake_frame.hpp"
#include "refused_step.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Holds what a worker knows of one handshake. */
        struct WorkerHandshake::State
        {
            /** @brief The cluster's secret. */
            SushiRuntime::span<const std::uint8_t> secret;

            /** @brief Gives the worker's key pair. */
            HandshakeKeySource draw_key;

            /** @brief The CHALLENGE that is due. */
            HandshakeFrame frame;

            /** @brief The worker's key pair, once open() has drawn it. */
            HandshakeKey key;
        };

        WorkerHandshake::WorkerHandshake(SushiRuntime::span<const std::uint8_t> secret,
                                         HandshakeKeySource keys)
            : state_(std::make_unique<State>(State{secret, std::move(keys),
                                                   HandshakeFrame::of<Wire::ChallengeMessage>(),
                                                   HandshakeKey()}))
        {

        }

        WorkerHandshake::~WorkerHandshake() = default;

        HandshakeStep WorkerHandshake::open()
        {
            const Result<HandshakeKey> drawn = state_->draw_key();
            if (!drawn)
                return refused_step(PeerRefusalCause::NoKey, drawn.error().message);
            state_->key = *drawn;

            Wire::HelloMessage hello;
            hello.worker_key = to_wire(state_->key.public_half);
            HandshakeStep step;
            // A HELLO has one length, far under the limit of a frame, so it always encodes.
            static_cast<void>(Wire::append_frame(hello, 0, step.reply));
            return step;
        }

        std::size_t WorkerHandshake::wanted() const noexcept
        {
            return state_->frame.wanted();
        }

        HandshakeStep WorkerHandshake::take(SushiRuntime::span<const std::byte> bytes)
        {
            std::optional<PeerRefusal> refusal = state_->frame.add(bytes);
            if (refusal.has_value())
                return refused_step(std::move(*refusal));
            if (!state_->frame.is_complete())
                return HandshakeStep();
            return answer_challenge();
        }

        HandshakeStep WorkerHandshake::answer_challenge() const
        {
            const Wire::ChallengeMessage challenge =
                state_->frame.message<Wire::ChallengeMessage>();
            const X25519Point master_key = to_octets(challenge.master_key);
            const std::optional<X25519Secret> shared =
                x25519_shared_value(state_->key.private_half, master_key);
            if (!shared)
                return refused_step(PeerRefusalCause::NotAHandshake,
                                    "the key in CHALLENGE agrees with no other key");

            const LinkKeys keys = derive_link_keys(state_->secret, *shared,
                                                   state_->key.public_half, master_key);
            const HandshakeProof received = to_octets(challenge.master_proof);
            if (!equal_in_constant_time(
                    SushiRuntime::span<const std::uint8_t>(received.data(), received.size()),
                    SushiRuntime::span<const std::uint8_t>(keys.master_proof.data(),
                                                           keys.master_proof.size())))
                return refused_step(PeerRefusalCause::WrongProof);

            Wire::ProofMessage proof;
            proof.worker_proof = to_wire(keys.worker_proof);
            HandshakeStep step;
            step.state = HandshakeState::Proven;
            // A proof has one length, far under the limit of a frame, so it always encodes.
            static_cast<void>(Wire::append_frame(proof, 0, step.reply));
            if (!state_->secret.empty())
                step.keys = DirectionKeys{keys.worker_key, keys.master_key};
            return step;
        }
    } // namespace Distributed
} // namespace SushiRuntime
