/**************************************************************************/
/* chacha20_poly1305.cpp                                                  */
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
 * @file chacha20_poly1305.cpp
 * @brief Implements ChaCha20-Poly1305 on its two parts.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#include <SushiRuntime/link_security/chacha20_poly1305.hpp>

#include <algorithm>
#include <array>
#include <cstdint>

#include <SushiRuntime/link_security/secret_bytes.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Names the block of the key stream the one-time key is taken from. */
            constexpr std::uint32_t K_KEY_BLOCK = 0;

            /** @brief Names the block of the key stream the message starts at. */
            constexpr std::uint32_t K_MESSAGE_BLOCK = 1;

            /** @brief Writes a byte count as eight little-endian bytes. */
            void store_count(std::uint64_t count, std::byte* target) noexcept
            {
                for (std::size_t index = 0; index < sizeof(count); ++index)
                    target[index] = static_cast<std::byte>(count >> (8 * index));
            }

            /** @brief Returns the tag over the readable bytes and the encrypted message. */
            CipherTag tag_of(const CipherKey& key, const CipherNonce& nonce,
                             span<const std::byte> readable,
                             span<const std::byte> encrypted) noexcept
            {
                const ChaCha20Block stream = chacha20_block(key, nonce, K_KEY_BLOCK);
                Poly1305Key one_time_key;
                std::copy_n(stream.bytes().begin(), one_time_key.bytes().size(),
                            one_time_key.bytes().begin());

                Poly1305 authenticator(one_time_key);
                authenticator.update(readable);
                authenticator.pad_block();
                authenticator.update(encrypted);
                authenticator.pad_block();

                std::array<std::byte, 2 * sizeof(std::uint64_t)> counts{};
                store_count(readable.size(), counts.data());
                store_count(encrypted.size(), counts.data() + sizeof(std::uint64_t));
                authenticator.update(span<const std::byte>(counts.data(), counts.size()));
                return authenticator.finish();
            }
        } // namespace

        CipherTag seal_in_place(const CipherKey& key, const CipherNonce& nonce,
                                span<const std::byte> readable, span<std::byte> message) noexcept
        {
            apply_chacha20(key, nonce, K_MESSAGE_BLOCK, message);
            return tag_of(key, nonce, readable,
                          span<const std::byte>(message.data(), message.size()));
        }

        bool open_in_place(const CipherKey& key, const CipherNonce& nonce,
                           span<const std::byte> readable, span<std::byte> message,
                           const CipherTag& tag) noexcept
        {
            const CipherTag expected = tag_of(
                key, nonce, readable, span<const std::byte>(message.data(), message.size()));
            if (!equal_in_constant_time(
                    span<const std::uint8_t>(expected.data(), expected.size()),
                    span<const std::uint8_t>(tag.data(), tag.size())))
                return false;
            apply_chacha20(key, nonce, K_MESSAGE_BLOCK, message);
            return true;
        }
    } // namespace Distributed
} // namespace SushiRuntime
