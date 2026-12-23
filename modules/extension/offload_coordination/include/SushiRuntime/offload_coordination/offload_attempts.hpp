/**************************************************************************/
/* offload_attempts.hpp                                                   */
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
 * @file offload_attempts.hpp
 * @brief Declares the bound on a node's dispatches in one run and the call that clears their count.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;
    }

    namespace Distributed
    {
        /** @brief Holds the dispatches to a worker one node may have in one run. */
        inline constexpr std::uint32_t K_MAXIMUM_OFFLOAD_ATTEMPTS = 2;

        /**
         * @brief Clears the dispatches a node that ends had, so its next run counts anew.
         * @pre The caller owns the node.
         */
        SUSHIRUNTIME_API void clear_attempts(Internal::Graph::Node& node) noexcept;
    } // namespace Distributed
} // namespace SushiRuntime
