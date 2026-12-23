/**************************************************************************/
/* secret_bytes.cpp                                                       */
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
 * @file secret_bytes.cpp
 * @brief Implements the helpers that compare and wipe secret bytes.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#include <SushiRuntime/link_security/secret_bytes.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        bool equal_in_constant_time(span<const std::uint8_t> left,
                                    span<const std::uint8_t> right) noexcept
        {
            if (left.size() != right.size())
                return false;

            std::uint8_t difference = 0;
            for (std::size_t index = 0; index < left.size(); ++index)
                difference = static_cast<std::uint8_t>(difference | (left[index] ^ right[index]));
            return difference == 0;
        }

        void wipe_bytes(std::uint8_t* bytes, std::size_t size) noexcept
        {
            volatile std::uint8_t* cursor = bytes;
            for (std::size_t index = 0; index < size; ++index)
                cursor[index] = 0;
        }
    } // namespace Distributed
} // namespace SushiRuntime
