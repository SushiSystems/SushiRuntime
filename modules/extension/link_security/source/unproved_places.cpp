/**************************************************************************/
/* unproved_places.cpp                                                    */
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
 * @file unproved_places.cpp
 * @brief Implements the choice of the unproved connection that gives up its place.
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#include <SushiRuntime/link_security/unproved_places.hpp>

#include <algorithm>

namespace SushiRuntime
{
    namespace Distributed
    {
        std::size_t place_to_give_up(span<const std::string> holders,
                                     const std::string& newcomer) noexcept
        {
            std::size_t chosen = 0;
            std::ptrdiff_t most_held = 0;
            for (std::size_t index = 0; index < holders.size(); ++index)
            {
                const std::ptrdiff_t held =
                    std::count(holders.begin(), holders.end(), holders[index]) +
                    (holders[index] == newcomer ? 1 : 0);
                if (held > most_held)
                {
                    most_held = held;
                    chosen = index;
                }
            }
            return chosen;
        }
    } // namespace Distributed
} // namespace SushiRuntime
