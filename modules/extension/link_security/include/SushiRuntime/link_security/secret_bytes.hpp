/**************************************************************************/
/* secret_bytes.hpp                                                       */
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
 * @file secret_bytes.hpp
 * @brief Declares the helpers that compare and wipe bytes nobody else may learn.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Reports whether two byte ranges are equal, in a time that does not depend on
         *        where they differ.
         * @return False for ranges of different lengths, which are no secret.
         */
        [[nodiscard]] SUSHIRUNTIME_API bool equal_in_constant_time(
            span<const std::uint8_t> left, span<const std::uint8_t> right) noexcept;

        /**
         * @brief Overwrites bytes with zeros through a volatile pointer, so the stores survive
         *        optimisation.
         * @param bytes May be null when @p size is zero.
         */
        SUSHIRUNTIME_API void wipe_bytes(std::uint8_t* bytes, std::size_t size) noexcept;
    } // namespace Distributed
} // namespace SushiRuntime
