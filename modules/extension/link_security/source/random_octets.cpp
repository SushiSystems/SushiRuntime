/**************************************************************************/
/* random_octets.cpp                                                      */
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
 * @file random_octets.cpp
 * @brief Defines draw_random_octets() over std::random_device.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#include <SushiRuntime/link_security/random_octets.hpp>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <random>
#include <string>

#include <SushiRuntime/core/error.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Counts the octets one draw gives; the standard promises 32 random bits. */
            constexpr std::size_t K_OCTETS_PER_DRAW = 4;
        } // namespace

        Result<void> draw_random_octets(span<std::uint8_t> octets)
        {
            std::string failure;
            try
            {
                std::random_device device;
                for (std::size_t offset = 0; offset < octets.size(); offset += K_OCTETS_PER_DRAW)
                {
                    const std::uint32_t draw = static_cast<std::uint32_t>(device());
                    const std::size_t count =
                        std::min(K_OCTETS_PER_DRAW, octets.size() - offset);
                    for (std::size_t index = 0; index < count; ++index)
                        octets[offset + index] = static_cast<std::uint8_t>(draw >> (8 * index));
                }
                return {};
            }
            catch (const std::exception& error)
            {
                failure = error.what();
            }

            return make_error(Error{ErrorCode::Unsupported,
                                    "std::random_device gives no random numbers: " + failure});
        }
    } // namespace Distributed
} // namespace SushiRuntime
