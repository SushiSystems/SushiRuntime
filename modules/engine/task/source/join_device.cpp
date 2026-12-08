/**************************************************************************/
/* join_device.cpp                                                        */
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
 * @file join_device.cpp
 * @brief Defines join_device_of().
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/task/join_device.hpp>

#include <SushiRuntime/task/node.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        std::optional<std::size_t> join_device_of(const Node& node) noexcept
        {
            if (const std::optional<std::size_t> placed = node.stated_placement())
                return placed;
            if (node.placed_split == nullptr)
                return std::nullopt;
            for (const SplitDispatchPart& entry : node.placed_split->parts)
            {
                if (const LocalQueue* local = entry.executor.local())
                    return local->index;
            }
            return std::nullopt;
        }
    } // namespace Internal::Graph
} // namespace SushiRuntime
