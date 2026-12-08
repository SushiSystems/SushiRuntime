/**************************************************************************/
/* join_device.hpp                                                        */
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
 * @file join_device.hpp
 * @brief Declares join_device_of(), the device of this machine where the parts of a split node meet.
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <optional>

#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;

        /**
         * @brief Returns the device of this machine where the parts of @p node meet: the fold runs there, a part a
         *        worker ran writes its bytes there, and a part a worker gave back runs there.
         *
         * It is the device the plan placed the node on; with none stated, the first part on this machine.
         * @return Nothing for a node with neither.
         */
        [[nodiscard]] SUSHIRUNTIME_API std::optional<std::size_t> join_device_of(const Node& node) noexcept;
    } // namespace Internal::Graph
} // namespace SushiRuntime
