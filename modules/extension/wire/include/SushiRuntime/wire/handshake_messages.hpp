/**************************************************************************/
/* handshake_messages.hpp                                                 */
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
 * @file handshake_messages.hpp
 * @brief Declares HELLO, CHALLENGE and PROOF, which two ends exchange before they are peers.
 * @author Mustafa Garip
 * @see modules/extension/wire/README.md
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/message_type.hpp>

#include <SushiRuntime/wire/wire_codec.hpp>

namespace SushiRuntime::Distributed::Wire
{
    /** @brief Holds the size of the public half of a handshake key in bytes. */
    inline constexpr std::size_t K_PUBLIC_KEY_BYTES = 32;

    /** @brief Holds the size of a handshake proof in bytes. */
    inline constexpr std::size_t K_PROOF_BYTES = 32;

    /**
     * @brief Opens the handshake with the worker's public key.
     */
    struct HelloMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::Hello;

        /** @brief Holds the one length the payload has. */
        static constexpr std::uint32_t K_PAYLOAD_BYTES = K_PUBLIC_KEY_BYTES;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, HelloMessage& out);

        /** @brief Holds the public half of the key the worker drew for this connection. */
        std::array<std::byte, K_PUBLIC_KEY_BYTES> worker_key{};
    };

    /**
     * @brief Answers a HELLO with the master's public key and its proof.
     */
    struct ChallengeMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::Challenge;

        /** @brief Holds the one length the payload has. */
        static constexpr std::uint32_t K_PAYLOAD_BYTES = K_PUBLIC_KEY_BYTES + K_PROOF_BYTES;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, ChallengeMessage& out);

        /** @brief Holds the public half of the key the master drew for this connection. */
        std::array<std::byte, K_PUBLIC_KEY_BYTES> master_key{};

        /** @brief Holds the master's proof that it knows the secret. */
        std::array<std::byte, K_PROOF_BYTES> master_proof{};
    };

    /**
     * @brief Answers a CHALLENGE with the worker's proof.
     */
    struct ProofMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::Proof;

        /** @brief Holds the one length the payload has. */
        static constexpr std::uint32_t K_PAYLOAD_BYTES = K_PROOF_BYTES;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, ProofMessage& out);

        /** @brief Holds the worker's proof that it knows the secret. */
        std::array<std::byte, K_PROOF_BYTES> worker_proof{};
    };
} // namespace SushiRuntime::Distributed::Wire
