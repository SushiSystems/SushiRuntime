/**************************************************************************/
/* poly1305.cpp                                                           */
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
 * @file poly1305.cpp
 * @brief Implements Poly1305 on five 26-bit limbs.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#include <SushiRuntime/link_security/poly1305.hpp>

#include <algorithm>
#include <cstring>

#include <SushiRuntime/link_security/secret_bytes.hpp>

#include "little_endian.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Holds the bits one limb keeps. */
            constexpr std::uint32_t K_LIMB_MASK = 0x3ffffffu;

            /** @brief Holds the bit above a whole block, inside the highest limb. */
            constexpr std::uint32_t K_WHOLE_BLOCK_BIT = 1u << 24;

            /** @brief Overwrites words that depend on a key. */
            template <std::size_t Count>
            void wipe_words(std::array<std::uint32_t, Count>& words) noexcept
            {
                wipe_bytes(reinterpret_cast<std::uint8_t*>(words.data()), sizeof(words));
            }
        } // namespace

        Poly1305::Poly1305(const Poly1305Key& key) noexcept
        {
            // RFC 8439, section 2.5.1, clamps the multiplier; the masks clamp each limb of it.
            const std::uint8_t* const bytes = key.bytes().data();
            multiplier_[0] = load_little_endian(bytes) & 0x3ffffffu;
            multiplier_[1] = (load_little_endian(bytes + 3) >> 2) & 0x3ffff03u;
            multiplier_[2] = (load_little_endian(bytes + 6) >> 4) & 0x3ffc0ffu;
            multiplier_[3] = (load_little_endian(bytes + 9) >> 6) & 0x3f03fffu;
            multiplier_[4] = (load_little_endian(bytes + 12) >> 8) & 0x00fffffu;
            for (std::size_t word = 0; word < addend_.size(); ++word)
                addend_[word] = load_little_endian(bytes + 16 + 4 * word);
        }

        Poly1305::~Poly1305()
        {
            wipe_words(multiplier_);
            wipe_words(sum_);
            wipe_words(addend_);
            wipe_bytes(block_.data(), block_.size());
        }

        void Poly1305::update(span<const std::byte> bytes) noexcept
        {
            const std::uint8_t* cursor = reinterpret_cast<const std::uint8_t*>(bytes.data());
            std::size_t left = bytes.size();
            if (left == 0)
                return;

            if (block_fill_ != 0)
            {
                const std::size_t taken = std::min(left, block_.size() - block_fill_);
                std::memcpy(block_.data() + block_fill_, cursor, taken);
                block_fill_ += taken;
                cursor += taken;
                left -= taken;
                if (block_fill_ < block_.size())
                    return;
                absorb(block_.data(), K_WHOLE_BLOCK_BIT);
                block_fill_ = 0;
            }

            for (; left >= K_POLY1305_BLOCK_BYTES; left -= K_POLY1305_BLOCK_BYTES)
            {
                absorb(cursor, K_WHOLE_BLOCK_BIT);
                cursor += K_POLY1305_BLOCK_BYTES;
            }

            if (left != 0)
                std::memcpy(block_.data(), cursor, left);
            block_fill_ = left;
        }

        void Poly1305::pad_block() noexcept
        {
            if (block_fill_ == 0)
                return;
            std::fill(block_.begin() + static_cast<std::ptrdiff_t>(block_fill_), block_.end(),
                      std::uint8_t{0});
            absorb(block_.data(), K_WHOLE_BLOCK_BIT);
            block_fill_ = 0;
        }

        CipherTag Poly1305::finish() noexcept
        {
            if (block_fill_ != 0)
            {
                // A short last block carries its closing bit as a byte of its own.
                block_[block_fill_] = 1;
                std::fill(block_.begin() + static_cast<std::ptrdiff_t>(block_fill_) + 1,
                          block_.end(), std::uint8_t{0});
                absorb(block_.data(), 0);
            }

            std::uint32_t carry = 0;
            for (int pass = 0; pass < 2; ++pass)
            {
                for (std::uint32_t& limb : sum_)
                {
                    limb += carry;
                    carry = limb >> 26;
                    limb &= K_LIMB_MASK;
                }
                carry *= 5;
            }
            sum_[0] += carry;

            // The sum less 2^130 - 5 replaces the sum when it is not negative.
            Number reduced{};
            carry = 5;
            for (std::size_t limb = 0; limb < K_LIMBS; ++limb)
            {
                reduced[limb] = sum_[limb] + carry;
                carry = reduced[limb] >> 26;
                reduced[limb] &= K_LIMB_MASK;
            }
            const std::uint32_t takes_reduced = 0u - carry;
            for (std::size_t limb = 0; limb < K_LIMBS; ++limb)
                sum_[limb] = (sum_[limb] & ~takes_reduced) | (reduced[limb] & takes_reduced);

            const std::array<std::uint32_t, 4> words = {
                sum_[0] | sum_[1] << 26, sum_[1] >> 6 | sum_[2] << 20,
                sum_[2] >> 12 | sum_[3] << 14, sum_[3] >> 18 | sum_[4] << 8};

            CipherTag tag{};
            std::uint64_t running = 0;
            for (std::size_t word = 0; word < words.size(); ++word)
            {
                running = (running >> 32) + words[word] + addend_[word];
                store_little_endian(static_cast<std::uint32_t>(running), tag.data() + 4 * word);
            }
            return tag;
        }

        void Poly1305::absorb(const std::uint8_t* block, std::uint32_t top) noexcept
        {
            const std::uint64_t h0 = sum_[0] + (load_little_endian(block) & K_LIMB_MASK);
            const std::uint64_t h1 =
                sum_[1] + ((load_little_endian(block + 3) >> 2) & K_LIMB_MASK);
            const std::uint64_t h2 =
                sum_[2] + ((load_little_endian(block + 6) >> 4) & K_LIMB_MASK);
            const std::uint64_t h3 =
                sum_[3] + ((load_little_endian(block + 9) >> 6) & K_LIMB_MASK);
            const std::uint64_t h4 = sum_[4] + ((load_little_endian(block + 12) >> 8) | top);

            const std::uint64_t r0 = multiplier_[0];
            const std::uint64_t r1 = multiplier_[1];
            const std::uint64_t r2 = multiplier_[2];
            const std::uint64_t r3 = multiplier_[3];
            const std::uint64_t r4 = multiplier_[4];

            // 2^130 equals 5 modulo the prime, so a limb above the fifth comes back times 5.
            const std::uint64_t s1 = r1 * 5;
            const std::uint64_t s2 = r2 * 5;
            const std::uint64_t s3 = r3 * 5;
            const std::uint64_t s4 = r4 * 5;

            std::array<std::uint64_t, K_LIMBS> product = {
                h0 * r0 + h1 * s4 + h2 * s3 + h3 * s2 + h4 * s1,
                h0 * r1 + h1 * r0 + h2 * s4 + h3 * s3 + h4 * s2,
                h0 * r2 + h1 * r1 + h2 * r0 + h3 * s4 + h4 * s3,
                h0 * r3 + h1 * r2 + h2 * r1 + h3 * r0 + h4 * s4,
                h0 * r4 + h1 * r3 + h2 * r2 + h3 * r1 + h4 * r0};

            std::uint64_t carry = 0;
            for (std::size_t limb = 0; limb < K_LIMBS; ++limb)
            {
                product[limb] += carry;
                carry = product[limb] >> 26;
                sum_[limb] = static_cast<std::uint32_t>(product[limb]) & K_LIMB_MASK;
            }
            const std::uint64_t folded = sum_[0] + carry * 5;
            sum_[0] = static_cast<std::uint32_t>(folded) & K_LIMB_MASK;
            sum_[1] += static_cast<std::uint32_t>(folded >> 26);
        }
    } // namespace Distributed
} // namespace SushiRuntime
