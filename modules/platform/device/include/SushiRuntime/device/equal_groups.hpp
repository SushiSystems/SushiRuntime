/**************************************************************************/
/* equal_groups.hpp                                                       */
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
 * @file equal_groups.hpp
 * @brief Defines number_equal_groups(), which numbers the groups of equal keys of a list.
 * @author Mustafa Garip
 * @see modules/platform/device/README.md
 */

#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

namespace SushiRuntime
{
    namespace Internal::Device
    {
        /**
         * @brief Numbers the groups of equal keys, in the order their first keys appear.
         * @tparam Key Compares with operator==.
         * @return Entry i is the group of keys[i]; the first group is 0.
         */
        template <typename Key>
        [[nodiscard]] std::vector<std::size_t> number_equal_groups(const std::vector<Key>& keys)
        {
            std::vector<std::size_t> groups;
            groups.reserve(keys.size());
            std::vector<std::size_t> firsts;
            for (std::size_t position = 0; position < keys.size(); ++position)
            {
                const auto same = std::find_if(firsts.begin(), firsts.end(),
                                               [&keys, position](std::size_t first)
                                               { return keys[first] == keys[position]; });
                groups.push_back(static_cast<std::size_t>(same - firsts.begin()));
                if (same == firsts.end())
                    firsts.push_back(position);
            }
            return groups;
        }
    } // namespace Internal::Device
} // namespace SushiRuntime
