/**************************************************************************/
/* master_handshake.cpp                                                   */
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
 * @file master_handshake.cpp
 * @brief Implements the master's part of the handshake.
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#include <SushiRuntime/link_security/master_handshake.hpp>

#include <optional>
#include <utility>

#include <SushiRuntime/wire/handshake_messages.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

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
        namespace
        {
            /** @brief Returns the REJECT(version) that tells a worker why it is closed. */
            std::vector<std::byte> version_reject(const PeerRefusal& refusal)
            {
                Wire::RejectMessage reject;
                reject.reason = Wire::RejectReason::Version;
                reject.sender_version = Wire::K_PROTOCOL_VERSION;
                reject.text = refusal.text;

                std::vector<std::byte> frame;
                if (Wire::append_frame(reject, 0, frame) != Wire::CodecStatus::Ok)
                    frame.clear();
                return frame;
            }
        } // namespace

        /** @brief Holds what a master knows of one handshake. */
        struct MasterHandshake::State
        {
            /** @brief The cluster's secret. */
            SushiRuntime::span<const std::uint8_t> secret;

            /** @brief Gives the master's key pair. */
            HandshakeKeySource draw_key;

            /** @brief The frame that is due: HELLO, then PROOF. */
            HandshakeFrame frame;

            /** @brief The proofs and keys of the connection, once HELLO has arrived. */
            std::optional<LinkKeys> keys;
        };

        MasterHandshake::MasterHandshake(SushiRuntime::span<const std::uint8_t> secret,
                                         HandshakeKeySource keys)
            : state_(std::make_unique<State>(State{secret, std::move(keys),
                                                   HandshakeFrame::of<Wire::HelloMessage>(),
                                                   std::nullopt}))
        {

        }

        MasterHandshake::~MasterHandshake() = default;

        HandshakeStep MasterHandshake::open()
        {
            return HandshakeStep();
        }

        std::size_t MasterHandshake::wanted() const noexcept
        {
            return state_->frame.wanted();
        }

        HandshakeStep MasterHandshake::take(SushiRuntime::span<const std::byte> bytes)
        {
            std::optional<PeerRefusal> refusal = state_->frame.add(bytes);
            if (refusal.has_value())
            {
                HandshakeStep step = refused_step(std::move(*refusal));
                if (step.refusal.cause == PeerRefusalCause::VersionMismatch)
                    step.reply = version_reject(step.refusal);
                return step;
            }
            if (!state_->frame.is_complete())
                return HandshakeStep();
            return state_->keys.has_value() ? judge_proof() : answer_hello();
        }

        HandshakeStep MasterHandshake::answer_hello()
        {
            const X25519Point worker_key =
                to_octets(state_->frame.message<Wire::HelloMessage>().worker_key);
            const Result<HandshakeKey> own = state_->draw_key();
            if (!own)
                return refused_step(PeerRefusalCause::NoKey, own.error().message);

            const std::optional<X25519Secret> shared =
                x25519_shared_value(own->private_half, worker_key);
            if (!shared)
                return refused_step(PeerRefusalCause::NotAHandshake,
                                    "the key in HELLO agrees with no other key");

            state_->keys =
                derive_link_keys(state_->secret, *shared, worker_key, own->public_half);
            state_->frame = HandshakeFrame::of<Wire::ProofMessage>();

            Wire::ChallengeMessage challenge;
            challenge.master_key = to_wire(own->public_half);
            challenge.master_proof = to_wire(state_->keys->master_proof);

            HandshakeStep step;
            // A challenge has one length, far under the limit of a frame, so it always encodes.
            static_cast<void>(Wire::append_frame(challenge, 0, step.reply));
            return step;
        }

        HandshakeStep MasterHandshake::judge_proof() const
        {
            const Wire::ProofMessage proof = state_->frame.message<Wire::ProofMessage>();
            const HandshakeProof received = to_octets(proof.worker_proof);
            const LinkKeys& keys = *state_->keys;
            if (!equal_in_constant_time(
                    SushiRuntime::span<const std::uint8_t>(received.data(), received.size()),
                    SushiRuntime::span<const std::uint8_t>(keys.worker_proof.data(),
                                                           keys.worker_proof.size())))
                return refused_step(PeerRefusalCause::WrongProof);

            HandshakeStep step;
            step.state = HandshakeState::Proven;
            if (!state_->secret.empty())
                step.keys = DirectionKeys{keys.master_key, keys.worker_key};
            return step;
        }
    } // namespace Distributed
} // namespace SushiRuntime
