/**************************************************************************/
/* octet_conversion.hpp                                                   */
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
 * @file octet_conversion.hpp
 * @brief Declares to_wire() and to_octets(), between the bytes of a frame and of a digest.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Returns the bytes of a nonce or a proof as a frame carries them. */
        template <std::size_t Count>
        [[nodiscard]] constexpr std::array<std::byte, Count>
        to_wire(const std::array<std::uint8_t, Count>& octets) noexcept
        {
            std::array<std::byte, Count> bytes{};
            for (std::size_t index = 0; index < Count; ++index)
                bytes[index] = static_cast<std::byte>(octets[index]);
            return bytes;
        }

        /** @brief Returns the bytes of a frame's field as the hashes and proofs take them. */
        template <std::size_t Count>
        [[nodiscard]] constexpr std::array<std::uint8_t, Count>
        to_octets(const std::array<std::byte, Count>& bytes) noexcept
        {
            std::array<std::uint8_t, Count> octets{};
            for (std::size_t index = 0; index < Count; ++index)
                octets[index] = std::to_integer<std::uint8_t>(bytes[index]);
            return octets;
        }
    } // namespace Distributed
} // namespace SushiRuntime
