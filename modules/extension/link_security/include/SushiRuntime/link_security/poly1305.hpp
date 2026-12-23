/**************************************************************************/
/* poly1305.hpp                                                           */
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
 * @file poly1305.hpp
 * @brief Declares Poly1305, the one-time authenticator of RFC 8439.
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
        /** @brief Counts the bytes of one block of a Poly1305 message. */
        inline constexpr std::size_t K_POLY1305_BLOCK_BYTES = 16;

        /** @brief Holds a key that authenticates one message and no other. */
        using Poly1305Key = SecretArray<32>;

        /** @brief Holds the tag of one message. */
        using CipherTag = std::array<std::uint8_t, 16>;

        /**
         * @brief Authenticates one message fed in pieces with Poly1305 (RFC 8439).
         *
         * No branch and no index depends on the key or on the message. The destructor wipes what
         * the key left behind.
         */
        class SUSHIRUNTIME_API Poly1305 final
        {
            public:
                /** @brief Starts a message under a key that is used for no other. */
                explicit Poly1305(const Poly1305Key& key) noexcept;

                /** @brief Wipes the key and the sum. */
                ~Poly1305();

                Poly1305(const Poly1305&) = delete;
                Poly1305& operator=(const Poly1305&) = delete;
                Poly1305(Poly1305&&) = delete;
                Poly1305& operator=(Poly1305&&) = delete;

                /** @brief Appends bytes to the message; an empty span changes nothing. */
                void update(span<const std::byte> bytes) noexcept;

                /** @brief Appends zeros up to the next whole block; none after a whole one. */
                void pad_block() noexcept;

                /**
                 * @brief Returns the tag of the bytes appended so far.
                 * @pre finish() has not been called on this object.
                 */
                [[nodiscard]] CipherTag finish() noexcept;

            private:
                /** @brief Counts the 26-bit limbs of a number below 2^130. */
                static constexpr std::size_t K_LIMBS = 5;

                /** @brief Holds a number below 2^130, the lowest limb first. */
                using Number = std::array<std::uint32_t, K_LIMBS>;

                /**
                 * @brief Adds one block to the sum and multiplies the sum by the key.
                 * @param top Holds the bit above the block: 1 << 24 for a whole one, else 0.
                 */
                void absorb(const std::uint8_t* block, std::uint32_t top) noexcept;

                /// @brief The multiplier, clamped as RFC 8439 asks.
                Number multiplier_{};

                /// @brief The sum over the blocks so far, not fully reduced.
                Number sum_{};

                /// @brief The number added to the sum at the end, as four words.
                std::array<std::uint32_t, 4> addend_{};

                /// @brief The bytes of the block that is not full yet.
                std::array<std::uint8_t, K_POLY1305_BLOCK_BYTES> block_{};

                /// @brief Counts the bytes held in block_.
                std::size_t block_fill_ = 0;
        };
    } // namespace Distributed
} // namespace SushiRuntime
