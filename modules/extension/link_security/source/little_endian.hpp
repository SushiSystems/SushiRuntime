/**************************************************************************/
/* little_endian.hpp                                                      */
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
 * @file little_endian.hpp
 * @brief Declares how the ciphers read and write a 32-bit word, lowest byte first.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#pragma once

#include <cstdint>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Returns the word that four bytes hold. */
        [[nodiscard]] inline std::uint32_t load_little_endian(const std::uint8_t* bytes) noexcept
        {
            return static_cast<std::uint32_t>(bytes[0]) |
                   static_cast<std::uint32_t>(bytes[1]) << 8 |
                   static_cast<std::uint32_t>(bytes[2]) << 16 |
                   static_cast<std::uint32_t>(bytes[3]) << 24;
        }

        /** @brief Writes a word into four bytes. */
        inline void store_little_endian(std::uint32_t word, std::uint8_t* bytes) noexcept
        {
            bytes[0] = static_cast<std::uint8_t>(word);
            bytes[1] = static_cast<std::uint8_t>(word >> 8);
            bytes[2] = static_cast<std::uint8_t>(word >> 16);
            bytes[3] = static_cast<std::uint8_t>(word >> 24);
        }
    } // namespace Distributed
} // namespace SushiRuntime
