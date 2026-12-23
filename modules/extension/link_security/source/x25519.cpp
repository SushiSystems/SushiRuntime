/**************************************************************************/
/* x25519.cpp                                                             */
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
 * @file x25519.cpp
 * @brief Defines X25519: the arithmetic modulo 2^255 - 19 and the Montgomery ladder.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#include <SushiRuntime/link_security/x25519.hpp>

#include <algorithm>

#include <SushiRuntime/link_security/secret_bytes.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Counts the limbs of a field element. */
            constexpr std::size_t K_LIMBS = 16;

            /** @brief Counts the bits a carried limb holds. */
            constexpr int K_LIMB_BITS = 16;

            /** @brief Selects the bits a carried limb holds. */
            constexpr std::int64_t K_LIMB_MASK = 0xffff;

            /** @brief Holds what 2^256, the weight above the last limb, is modulo the prime. */
            constexpr std::int64_t K_WRAPPED_WEIGHT = 38;

            /** @brief Holds the highest bit of a private key the ladder reads. */
            constexpr int K_HIGHEST_KEY_BIT = 254;

            static_assert((std::int64_t{-1} >> 1) == -1, "carry() needs an arithmetic shift");

            /**
             * @brief Holds a number modulo the prime 2^255 - 19; limb i weighs 2^(16 i).
             *
             * It is carried when each limb holds 16 bits, the first one give or take 38. Between
             * two carries a limb may hold more or fall below zero.
             */
            using FieldElement = std::array<std::int64_t, K_LIMBS>;

            /** @brief Holds the prime. */
            constexpr FieldElement K_PRIME = {0xffed, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff,
                                              0xffff, 0xffff, 0xffff, 0xffff, 0xffff, 0xffff,
                                              0xffff, 0xffff, 0xffff, 0x7fff};

            /** @brief Holds 121665, the constant of the curve in the ladder's doubling. */
            constexpr FieldElement K_CURVE_CONSTANT = {0xdb41, 1};

            /** @brief Holds the point every public key is a multiple of: 9. */
            constexpr X25519Point K_BASE_POINT = {9};

            /** @brief Moves what a limb holds beyond its 16 bits to the next, once around. */
            void carry(FieldElement& value) noexcept
            {
                for (std::size_t index = 0; index < K_LIMBS; ++index)
                {
                    const std::int64_t excess = value[index] >> K_LIMB_BITS;
                    value[index] &= K_LIMB_MASK;
                    if (index + 1 < K_LIMBS)
                        value[index + 1] += excess;
                    else
                        value[0] += K_WRAPPED_WEIGHT * excess;
                }
            }

            /** @brief Returns the sum, without a carry. */
            FieldElement add(const FieldElement& left, const FieldElement& right) noexcept
            {
                FieldElement sum;
                for (std::size_t index = 0; index < K_LIMBS; ++index)
                    sum[index] = left[index] + right[index];
                return sum;
            }

            /** @brief Returns the difference, without a carry. */
            FieldElement subtract(const FieldElement& left, const FieldElement& right) noexcept
            {
                FieldElement difference;
                for (std::size_t index = 0; index < K_LIMBS; ++index)
                    difference[index] = left[index] - right[index];
                return difference;
            }

            /**
             * @brief Returns the product, carried.
             * @pre Each factor is carried, or one sum or difference of two that are.
             */
            FieldElement multiply(const FieldElement& left, const FieldElement& right) noexcept
            {
                std::array<std::int64_t, 2 * K_LIMBS> wide{};
                for (std::size_t row = 0; row < K_LIMBS; ++row)
                    for (std::size_t column = 0; column < K_LIMBS; ++column)
                        wide[row + column] += left[row] * right[column];

                FieldElement product;
                for (std::size_t index = 0; index < K_LIMBS; ++index)
                    product[index] = wide[index] + K_WRAPPED_WEIGHT * wide[index + K_LIMBS];
                carry(product);
                carry(product);
                return product;
            }

            /** @brief Returns the inverse as the power 2^255 - 21; zero gives zero. */
            FieldElement invert(const FieldElement& value) noexcept
            {
                FieldElement power = value;
                for (int bit = 253; bit >= 0; --bit)
                {
                    power = multiply(power, power);
                    // The exponent has every bit but these two.
                    if (bit != 2 && bit != 4)
                        power = multiply(power, value);
                }
                return power;
            }

            /** @brief Exchanges two elements when @p chosen is 1 and leaves them when it is 0. */
            void swap_if(std::int64_t chosen, FieldElement& left, FieldElement& right) noexcept
            {
                const std::int64_t mask = -chosen;
                for (std::size_t index = 0; index < K_LIMBS; ++index)
                {
                    const std::int64_t change = mask & (left[index] ^ right[index]);
                    left[index] ^= change;
                    right[index] ^= change;
                }
            }

            /** @brief Subtracts the prime from a carried value that is not below it. */
            void subtract_prime_once(FieldElement& value) noexcept
            {
                FieldElement less;
                std::int64_t borrow = 0;
                for (std::size_t index = 0; index < K_LIMBS; ++index)
                {
                    const std::int64_t difference = value[index] - K_PRIME[index] - borrow;
                    borrow = (difference >> K_LIMB_BITS) & 1;
                    less[index] = difference & K_LIMB_MASK;
                }
                swap_if(1 - borrow, value, less);
            }

            /** @brief Reads a point, whose highest bit has no meaning. */
            FieldElement load(const X25519Point& point) noexcept
            {
                FieldElement value;
                for (std::size_t index = 0; index < K_LIMBS; ++index)
                    value[index] = point[2 * index] | (std::int64_t{point[2 * index + 1]} << 8);
                value[K_LIMBS - 1] &= 0x7fff;
                return value;
            }

            /** @brief Writes a carried value in its one form below the prime. */
            X25519Secret store(FieldElement value) noexcept
            {
                // The carry leaves a value below 2^256, which is the prime twice and 38 more.
                carry(value);
                subtract_prime_once(value);
                subtract_prime_once(value);

                X25519Secret stored;
                const span<std::uint8_t> bytes = stored.bytes();
                for (std::size_t index = 0; index < K_LIMBS; ++index)
                {
                    bytes[2 * index] = static_cast<std::uint8_t>(value[index] & 0xff);
                    bytes[2 * index + 1] = static_cast<std::uint8_t>(value[index] >> 8);
                }
                return stored;
            }

            /** @brief Returns a private key with the five bits fixed that RFC 7748 fixes. */
            X25519Secret clamp(const X25519Secret& private_key) noexcept
            {
                X25519Secret clamped = private_key;
                const span<std::uint8_t> bytes = clamped.bytes();
                bytes[0] &= 0xf8;
                bytes[K_X25519_BYTES - 1] &= 0x7f;
                bytes[K_X25519_BYTES - 1] |= 0x40;
                return clamped;
            }

            /**
             * @brief Climbs the Montgomery ladder of one point and wipes its two rungs at the end.
             *
             * Each rung is a point as a fraction x / z. They stay one multiple of the point apart.
             */
            class Ladder final
            {
                public:
                    /** @brief Stands on the multiples 0 and 1 of @p point. */
                    explicit Ladder(const FieldElement& point) noexcept
                        : point_(point), upper_x_(point)
                    {

                    }

                    /** @brief Wipes the rungs. */
                    ~Ladder()
                    {
                        for (FieldElement* part : {&lower_x_, &lower_z_, &upper_x_, &upper_z_})
                            wipe_bytes(reinterpret_cast<std::uint8_t*>(part->data()),
                                       sizeof(FieldElement));
                    }

                    Ladder(const Ladder&) = delete;
                    Ladder& operator=(const Ladder&) = delete;
                    Ladder(Ladder&&) = delete;
                    Ladder& operator=(Ladder&&) = delete;

                    /** @brief Doubles both multiples and adds one point when @p bit is 1. */
                    void climb(std::int64_t bit) noexcept
                    {
                        swap_rungs(bit);
                        const FieldElement sum = add(lower_x_, lower_z_);
                        const FieldElement difference = subtract(lower_x_, lower_z_);
                        const FieldElement sum_squared = multiply(sum, sum);
                        const FieldElement difference_squared = multiply(difference, difference);
                        const FieldElement gap = subtract(sum_squared, difference_squared);
                        const FieldElement first = multiply(subtract(upper_x_, upper_z_), sum);
                        const FieldElement second = multiply(add(upper_x_, upper_z_), difference);
                        const FieldElement joined = add(first, second);
                        const FieldElement parted = subtract(first, second);

                        upper_x_ = multiply(joined, joined);
                        upper_z_ = multiply(point_, multiply(parted, parted));
                        lower_x_ = multiply(sum_squared, difference_squared);
                        lower_z_ = multiply(
                            gap, add(sum_squared, multiply(K_CURVE_CONSTANT, gap)));
                        swap_rungs(bit);
                    }

                    /** @brief Returns the lower multiple as one number. */
                    [[nodiscard]] X25519Secret lower() const noexcept
                    {
                        return store(multiply(lower_x_, invert(lower_z_)));
                    }

                private:
                    /** @brief Exchanges the rungs when @p bit is 1. */
                    void swap_rungs(std::int64_t bit) noexcept
                    {
                        swap_if(bit, lower_x_, upper_x_);
                        swap_if(bit, lower_z_, upper_z_);
                    }

                    /// @brief The point whose multiples the rungs are.
                    const FieldElement point_;

                    /// @brief The lower rung's numerator.
                    FieldElement lower_x_{1};

                    /// @brief The lower rung's denominator.
                    FieldElement lower_z_{};

                    /// @brief The upper rung's numerator.
                    FieldElement upper_x_;

                    /// @brief The upper rung's denominator.
                    FieldElement upper_z_{1};
            };
        } // namespace

        X25519Secret x25519(const X25519Secret& private_key, const X25519Point& point) noexcept
        {
            const X25519Secret clamped = clamp(private_key);
            const span<const std::uint8_t> bits = clamped.bytes();
            Ladder ladder(load(point));
            for (int bit = K_HIGHEST_KEY_BIT; bit >= 0; --bit)
                ladder.climb((bits[static_cast<std::size_t>(bit / 8)] >> (bit % 8)) & 1);
            return ladder.lower();
        }

        X25519Point x25519_public_key(const X25519Secret& private_key) noexcept
        {
            const X25519Secret product = x25519(private_key, K_BASE_POINT);
            const span<const std::uint8_t> bytes = product.bytes();
            X25519Point public_key;
            std::copy(bytes.begin(), bytes.end(), public_key.begin());
            return public_key;
        }

        std::optional<X25519Secret> x25519_shared_value(
            const X25519Secret& private_key, const X25519Point& other_public_key) noexcept
        {
            const X25519Secret shared = x25519(private_key, other_public_key);
            if (equal_in_constant_time(shared.bytes(), X25519Secret().bytes()))
                return std::nullopt;
            return shared;
        }
    } // namespace Distributed
} // namespace SushiRuntime
