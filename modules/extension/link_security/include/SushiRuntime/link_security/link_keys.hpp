/**************************************************************************/
/* link_keys.hpp                                                          */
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
 * @file link_keys.hpp
 * @brief Declares LinkKeys, the four values the two ends of a connection derive from the secret.
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#pragma once

#include <array>
#include <cstdint>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>

#include <SushiRuntime/link_security/chacha20.hpp>
#include <SushiRuntime/link_security/x25519.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Holds what one end sends to show that it holds the secret. */
        using HandshakeProof = std::array<std::uint8_t, 32>;

        /**
         * @brief Holds the values both ends of one connection derive.
         *
         * Knowing one of them helps nobody to find another.
         */
        struct LinkKeys
        {
            /** @brief Holds the proof the master owes. */
            HandshakeProof master_proof{};

            /** @brief Holds the proof the worker owes. */
            HandshakeProof worker_proof{};

            /** @brief Holds the key that seals the frames of the master. */
            CipherKey master_key;

            /** @brief Holds the key that seals the frames of the worker. */
            CipherKey worker_key;
        };

        /**
         * @brief Derives the four values with HKDF-SHA256; it takes both inputs to find one.
         * @param secret The cluster's secret; an empty one leaves the shared value alone.
         * @param shared_value What the key pairs of the connection's two ends agree on.
         * @param worker_key The public half of the worker's pair.
         * @param master_key The public half of the master's pair.
         */
        [[nodiscard]] SUSHIRUNTIME_API LinkKeys derive_link_keys(
            span<const std::uint8_t> secret, const X25519Secret& shared_value,
            const X25519Point& worker_key, const X25519Point& master_key) noexcept;
    } // namespace Distributed
} // namespace SushiRuntime
