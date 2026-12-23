/**************************************************************************/
/* hmac_sha256.cpp                                                        */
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
 * @file hmac_sha256.cpp
 * @brief Implements HmacSha256 on Sha256.
 * @author Mustafa Garip
 */

#include <SushiRuntime/link_security/hmac_sha256.hpp>

#include <cstring>

#include <SushiRuntime/link_security/secret_bytes.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Holds the byte RFC 2104 XORs into the key block of the inner hash. */
            constexpr std::uint8_t K_INNER_PAD = 0x36u;

            /** @brief Holds the byte RFC 2104 XORs into the key block of the outer hash. */
            constexpr std::uint8_t K_OUTER_PAD = 0x5cu;
        } // namespace

        HmacSha256::HmacSha256(span<const std::uint8_t> key) noexcept
        {
            std::array<std::uint8_t, K_SHA256_BLOCK_BYTES> key_block{};
            if (key.size() > K_SHA256_BLOCK_BYTES)
            {
                const Sha256Digest hashed_key = sha256(key);
                std::memcpy(key_block.data(), hashed_key.data(), hashed_key.size());
            }
            else if (!key.empty())
            {
                std::memcpy(key_block.data(), key.data(), key.size());
            }

            std::array<std::uint8_t, K_SHA256_BLOCK_BYTES> inner_pad;
            for (std::size_t index = 0; index < K_SHA256_BLOCK_BYTES; ++index)
            {
                inner_pad[index] = static_cast<std::uint8_t>(key_block[index] ^ K_INNER_PAD);
                outer_pad_[index] = static_cast<std::uint8_t>(key_block[index] ^ K_OUTER_PAD);
            }

            inner_.update(span<const std::uint8_t>(inner_pad.data(), inner_pad.size()));
            wipe_bytes(key_block.data(), key_block.size());
            wipe_bytes(inner_pad.data(), inner_pad.size());
        }

        HmacSha256::~HmacSha256()
        {
            wipe_bytes(outer_pad_.data(), outer_pad_.size());
        }

        void HmacSha256::update(span<const std::uint8_t> bytes) noexcept
        {
            inner_.update(bytes);
        }

        Sha256Digest HmacSha256::finish() noexcept
        {
            const Sha256Digest inner_digest = inner_.finish();

            Sha256 outer;
            outer.update(span<const std::uint8_t>(outer_pad_.data(), outer_pad_.size()));
            outer.update(span<const std::uint8_t>(inner_digest.data(), inner_digest.size()));
            return outer.finish();
        }

        Sha256Digest hmac_sha256(span<const std::uint8_t> key,
                                 span<const std::uint8_t> message) noexcept
        {
            HmacSha256 authenticator(key);
            authenticator.update(message);
            return authenticator.finish();
        }

    } // namespace Distributed
} // namespace SushiRuntime
