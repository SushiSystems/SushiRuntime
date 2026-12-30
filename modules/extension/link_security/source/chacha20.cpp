/**************************************************************************/
/* chacha20.cpp                                                           */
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
 * @file chacha20.cpp
 * @brief Implements ChaCha20, four blocks of the key stream at a time.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#include <SushiRuntime/link_security/chacha20.hpp>

#include <algorithm>

#include <SushiRuntime/link_security/secret_bytes.hpp>

#include "little_endian.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Counts the blocks one pass computes side by side. */
            constexpr std::size_t K_LANES = 4;

            /** @brief Counts the 32-bit words of the cipher's state. */
            constexpr std::size_t K_STATE_WORDS = 16;

            /** @brief Counts the double rounds of one block. */
            constexpr int K_DOUBLE_ROUNDS = 10;

            /** @brief Holds the first state word of the key. */
            constexpr std::size_t K_KEY_WORD = 4;

            /** @brief Holds the state word that counts blocks. */
            constexpr std::size_t K_COUNTER_WORD = 12;

            /** @brief Holds the first state word of the nonce. */
            constexpr std::size_t K_NONCE_WORD = 13;

            /** @brief Holds the words "expand 32-byte k", which open every state. */
            constexpr std::array<std::uint32_t, 4> K_STATE_OPENING = {0x61707865u, 0x3320646eu,
                                                                      0x79622d32u, 0x6b206574u};

            /** @brief Holds one state word of every lane; an operation on it reaches all lanes. */
            using Lanes = std::uint32_t __attribute__((vector_size(4 * K_LANES)));

            /** @brief Holds the states of all lanes, word by word. */
            using States = std::array<Lanes, K_STATE_WORDS>;

            /** @brief Holds the key stream one pass produces. */
            using StreamBytes = std::array<std::uint8_t, K_LANES * K_CHACHA20_BLOCK_BYTES>;

            /** @brief Returns the lanes that all hold one word. */
            Lanes spread(std::uint32_t word) noexcept
            {
                return Lanes{word, word, word, word};
            }

            /** @brief Returns every lane rotated left. */
            template <int Bits>
            Lanes rotate(Lanes lanes) noexcept
            {
                return (lanes << Bits) | (lanes >> (32 - Bits));
            }

            /** @brief Runs the quarter round on four words of every state. */
            template <std::size_t A, std::size_t B, std::size_t C, std::size_t D>
            void quarter_round(States& states) noexcept
            {
                states[A] += states[B];
                states[D] = rotate<16>(states[D] ^ states[A]);
                states[C] += states[D];
                states[B] = rotate<12>(states[B] ^ states[C]);
                states[A] += states[B];
                states[D] = rotate<8>(states[D] ^ states[A]);
                states[C] += states[D];
                states[B] = rotate<7>(states[B] ^ states[C]);
            }

            /**
             * @brief Produces the key stream of one message, four blocks at a time.
             *
             * The states hold the key, so the destructor wipes them and the stream.
             */
            class KeyStream final
            {
                public:
                    /** @brief Opens the stream at the block that @p counter names. */
                    KeyStream(const CipherKey& key, const CipherNonce& nonce,
                              std::uint32_t counter) noexcept
                    {
                        for (std::size_t word = 0; word < K_STATE_OPENING.size(); ++word)
                            opening_[word] = spread(K_STATE_OPENING[word]);
                        const span<const std::uint8_t> key_bytes = key.bytes();
                        for (std::size_t word = 0; word < key_bytes.size() / 4; ++word)
                            opening_[K_KEY_WORD + word] =
                                spread(load_little_endian(key_bytes.data() + 4 * word));
                        for (std::size_t word = 0; word < nonce.size() / 4; ++word)
                            opening_[K_NONCE_WORD + word] =
                                spread(load_little_endian(nonce.data() + 4 * word));
                        opening_[K_COUNTER_WORD] = spread(counter) + Lanes{0, 1, 2, 3};
                    }

                    /** @brief Wipes the states and the stream. */
                    ~KeyStream()
                    {
                        wipe_bytes(reinterpret_cast<std::uint8_t*>(&opening_), sizeof(opening_));
                        wipe_bytes(reinterpret_cast<std::uint8_t*>(&states_), sizeof(states_));
                        wipe_bytes(stream_.data(), stream_.size());
                    }

                    KeyStream(const KeyStream&) = delete;
                    KeyStream& operator=(const KeyStream&) = delete;
                    KeyStream(KeyStream&&) = delete;
                    KeyStream& operator=(KeyStream&&) = delete;

                    /** @brief Returns the next four blocks, valid until the next call. */
                    const StreamBytes& next() noexcept
                    {
                        states_ = opening_;
                        for (int round = 0; round < K_DOUBLE_ROUNDS; ++round)
                        {
                            quarter_round<0, 4, 8, 12>(states_);
                            quarter_round<1, 5, 9, 13>(states_);
                            quarter_round<2, 6, 10, 14>(states_);
                            quarter_round<3, 7, 11, 15>(states_);
                            quarter_round<0, 5, 10, 15>(states_);
                            quarter_round<1, 6, 11, 12>(states_);
                            quarter_round<2, 7, 8, 13>(states_);
                            quarter_round<3, 4, 9, 14>(states_);
                        }
                        for (std::size_t word = 0; word < K_STATE_WORDS; ++word)
                            states_[word] += opening_[word];

                        std::uint8_t* cursor = stream_.data();
                        for (std::size_t lane = 0; lane < K_LANES; ++lane)
                            for (std::size_t word = 0; word < K_STATE_WORDS; ++word, cursor += 4)
                                store_little_endian(states_[word][lane], cursor);

                        opening_[K_COUNTER_WORD] += spread(K_LANES);
                        return stream_;
                    }

                private:
                    /// @brief The states of the next four blocks before their rounds.
                    alignas(Lanes) States opening_;

                    /// @brief The states the rounds work on.
                    alignas(Lanes) States states_{};

                    /// @brief The blocks next() produced last.
                    StreamBytes stream_{};
            };

            // MSVC's std::array is packed to 8 bytes, below what a lane's instructions need.
            static_assert(alignof(KeyStream) >= alignof(Lanes),
                          "The states must lie where a vector instruction can read them.");
        } // namespace

        ChaCha20Block chacha20_block(const CipherKey& key, const CipherNonce& nonce,
                                     std::uint32_t counter) noexcept
        {
            KeyStream stream(key, nonce, counter);
            const StreamBytes& blocks = stream.next();
            ChaCha20Block block;
            std::copy_n(blocks.begin(), block.bytes().size(), block.bytes().begin());
            return block;
        }

        void apply_chacha20(const CipherKey& key, const CipherNonce& nonce, std::uint32_t counter,
                            span<std::byte> bytes) noexcept
        {
            KeyStream stream(key, nonce, counter);
            for (std::size_t offset = 0; offset < bytes.size();)
            {
                const StreamBytes& blocks = stream.next();
                std::byte* const target = bytes.data() + offset;
                const std::size_t count = std::min(blocks.size(), bytes.size() - offset);
                for (std::size_t index = 0; index < count; ++index)
                    target[index] ^= static_cast<std::byte>(blocks[index]);
                offset += count;
            }
        }
    } // namespace Distributed
} // namespace SushiRuntime
