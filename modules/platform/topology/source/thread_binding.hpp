/**************************************************************************/
/* thread_binding.hpp                                                     */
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
 * @file thread_binding.hpp
 * @brief Declares the calls of the operating system that bind a thread to a core.
 * @author Mustafa Garip
 * @see modules/platform/topology/README.md
 */

#pragma once

#include <cstdint>

namespace SushiRuntime
{
    namespace Internal::Topology
    {
        /** @brief Returns how many logical cores the operating system can name. */
        [[nodiscard]] int logical_core_limit() noexcept;

        /**
         * @brief Binds the calling thread to one core and returns the OS error, 0 when bound.
         * @pre core_id is in [0, logical_core_limit()).
         */
        [[nodiscard]] std::uint32_t bind_calling_thread(int core_id) noexcept;
    } // namespace Internal::Topology
} // namespace SushiRuntime
