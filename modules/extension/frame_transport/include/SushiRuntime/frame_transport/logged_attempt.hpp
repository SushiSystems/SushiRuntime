/**************************************************************************/
/* logged_attempt.hpp                                                     */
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
 * @file logged_attempt.hpp
 * @brief Declares is_logged_attempt(), which spaces the repeated lines of a loop that fails.
 * @author Mustafa Garip
 * @see modules/extension/frame_transport/README.md
 */

#pragma once

#include <cstdint>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Returns whether a loop logs its n-th failure: the first, then every tenth. */
        [[nodiscard]] constexpr bool is_logged_attempt(std::uint64_t attempt) noexcept
        {
            constexpr std::uint64_t logged_every = 10;
            return attempt == 1 || attempt % logged_every == 0;
        }
    } // namespace Distributed
} // namespace SushiRuntime
