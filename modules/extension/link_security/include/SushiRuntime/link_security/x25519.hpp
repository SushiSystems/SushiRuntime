/**************************************************************************/
/* x25519.hpp                                                             */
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
 * @file x25519.hpp
 * @brief Declares X25519, the key agreement of RFC 7748 on Curve25519.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>

#include <SushiRuntime/core/export.hpp>

#include <SushiRuntime/link_security/secret_array.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Counts the bytes of a private key, of a public key and of a shared value. */
        inline constexpr std::size_t K_X25519_BYTES = 32;

        /** @brief Holds a point of the curve, such as a public key, as it travels. */
        using X25519Point = std::array<std::uint8_t, K_X25519_BYTES>;

        /** @brief Holds a private key or a shared value. */
        using X25519Secret = SecretArray<K_X25519_BYTES>;

        /**
         * @brief Multiplies a point of the curve by a private key.
         *
         * No branch and no memory access depends on the key.
         * @param private_key Any 32 bytes; five of their bits are fixed before use.
         */
        [[nodiscard]] SUSHIRUNTIME_API X25519Secret x25519(const X25519Secret& private_key,
                                                           const X25519Point& point) noexcept;

        /** @brief Returns the public key that belongs to a private key. */
        [[nodiscard]] SUSHIRUNTIME_API X25519Point x25519_public_key(
            const X25519Secret& private_key) noexcept;

        /**
         * @brief Returns the value two ends share: each finds it from its own private key and the
         *        other's public key.
         * @return Nothing when @p other_public_key gives zero for every private key.
         */
        [[nodiscard]] SUSHIRUNTIME_API std::optional<X25519Secret> x25519_shared_value(
            const X25519Secret& private_key, const X25519Point& other_public_key) noexcept;
    } // namespace Distributed
} // namespace SushiRuntime
