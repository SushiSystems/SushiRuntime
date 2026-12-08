/**************************************************************************/
/* whole_map.hpp                                                          */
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
 * @file whole_map.hpp
 * @brief Declares WholeMap, the range map whose every part touches the whole operand.
 * @author Mustafa Garip
 * @see modules/foundation/machine/README.md
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/machine/split_part.hpp>

namespace SushiRuntime
{
    /**
     * @brief Maps every non-empty part to the first bytes of the operand, such as a vector every
     *        part reads in full.
     * @see modules/foundation/machine/README.md
     */
    struct WholeMap
    {
        std::uint64_t bytes = 0; /**< Bytes of the operand every part touches. */

        /** @brief Returns one run of bytes from offset 0, or no run for an empty part. @pre part.begin <= part.end. */
        [[nodiscard]] constexpr ByteRuns region_of(const SplitPart& part) const noexcept
        {
            if (part.end == part.begin || bytes == 0)
                return ByteRuns{};
            return ByteRuns{0, bytes, bytes, 1};
        }

        /** @brief Returns true: every part gives the same bytes, whatever the extent. */
        [[nodiscard]] constexpr bool fits(std::uint64_t) const noexcept
        {
            return true;
        }

        /** @brief Returns whether every field is equal. */
        [[nodiscard]] constexpr bool operator==(const WholeMap& other) const noexcept
        {
            return bytes == other.bytes;
        }

        /** @brief Returns whether a field differs. */
        [[nodiscard]] constexpr bool operator!=(const WholeMap& other) const noexcept
        {
            return !(*this == other);
        }
    };
} // namespace SushiRuntime
