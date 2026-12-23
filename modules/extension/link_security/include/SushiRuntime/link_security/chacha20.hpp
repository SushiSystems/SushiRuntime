/**************************************************************************/
/* chacha20.hpp                                                           */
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
 * @file chacha20.hpp
 * @brief Declares the ChaCha20 stream cipher of RFC 8439.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>

#include <SushiRuntime/link_security/secret_array.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Counts the bytes of one block of the key stream. */
        inline constexpr std::size_t K_CHACHA20_BLOCK_BYTES = 64;

        /** @brief Holds the key of a cipher. */
        using CipherKey = SecretArray<32>;

        /** @brief Holds the nonce of one message; no two messages under a key share one. */
        using CipherNonce = std::array<std::uint8_t, 12>;

        /** @brief Holds one block of the key stream. */
        using ChaCha20Block = SecretArray<K_CHACHA20_BLOCK_BYTES>;

        /** @brief Returns the block of the key stream that a counter names. */
        [[nodiscard]] SUSHIRUNTIME_API ChaCha20Block chacha20_block(
            const CipherKey& key, const CipherNonce& nonce, std::uint32_t counter) noexcept;

        /**
         * @brief Encrypts or decrypts bytes in place: XORs them with the key stream.
         * @param counter Names the block of the first byte.
         * @pre The blocks of @p bytes end below 2^32.
         */
        SUSHIRUNTIME_API void apply_chacha20(const CipherKey& key, const CipherNonce& nonce,
                                             std::uint32_t counter,
                                             span<std::byte> bytes) noexcept;
    } // namespace Distributed
} // namespace SushiRuntime
