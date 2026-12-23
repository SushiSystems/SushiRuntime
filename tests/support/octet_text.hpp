/**************************************************************************/
/* octet_text.hpp                                                         */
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
 * @file octet_text.hpp
 * @brief Views text and vectors as octets and converts octets from and to hexadecimal text.
 * @see tests/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <SushiRuntime/core/span.hpp>

namespace TestSupport
{

/** @brief Returns the octets of @p text as a span, without its terminator. */
[[nodiscard]] inline SushiRuntime::span<const std::uint8_t> bytes_of(std::string_view text)
{
    return { reinterpret_cast<const std::uint8_t*>(text.data()), text.size() };
}

/** @brief Returns the octets of @p bytes as a span. */
[[nodiscard]] inline SushiRuntime::span<const std::uint8_t>
bytes_of(const std::vector<std::uint8_t>& bytes)
{
    return { bytes.data(), bytes.size() };
}

/** @brief Returns the one-byte values first, first + 1, ... of the given count. */
template <typename Byte = std::uint8_t>
[[nodiscard]] std::vector<Byte> counting(std::uint8_t first, std::size_t count)
{
    std::vector<Byte> bytes(count);
    for (std::size_t index = 0; index < count; ++index)
        bytes[index] = static_cast<Byte>(first + index);
    return bytes;
}

/** @brief Returns the value of one lowercase hexadecimal digit. */
[[nodiscard]] constexpr unsigned value_of_digit(char digit) noexcept
{
    return static_cast<unsigned>(digit <= '9' ? digit - '0' : digit - 'a' + 10);
}

/**
 * @brief Returns the one-byte values that pairs of lowercase hexadecimal digits name.
 * @pre @p digits holds nothing but such pairs.
 */
template <typename Byte = std::uint8_t>
[[nodiscard]] std::vector<Byte> from_hex(std::string_view digits)
{
    std::vector<Byte> bytes(digits.size() / 2);
    for (std::size_t index = 0; index < bytes.size(); ++index)
        bytes[index] = static_cast<Byte>(value_of_digit(digits[2 * index]) << 4 |
                                         value_of_digit(digits[2 * index + 1]));
    return bytes;
}

/**
 * @brief Returns the octets that hexadecimal digits name; those past the last digit are zero.
 * @pre @p digits names at most @p Size octets.
 */
template <std::size_t Size>
[[nodiscard]] std::array<std::uint8_t, Size> array_from_hex(std::string_view digits)
{
    std::array<std::uint8_t, Size> octets{};
    const std::vector<std::uint8_t> named = from_hex(digits);
    for (std::size_t index = 0; index < named.size(); ++index)
        octets[index] = named[index];
    return octets;
}

/** @brief Returns the one-byte values of a container as lowercase hexadecimal digits. */
template <typename Container>
[[nodiscard]] std::string to_hex(const Container& bytes)
{
    static constexpr char K_DIGITS[] = "0123456789abcdef";
    std::string text;
    text.reserve(bytes.size() * 2);
    for (const auto byte : bytes)
    {
        const unsigned value = static_cast<unsigned>(byte);
        text.push_back(K_DIGITS[value >> 4]);
        text.push_back(K_DIGITS[value & 0x0fu]);
    }
    return text;
}

} // namespace TestSupport
