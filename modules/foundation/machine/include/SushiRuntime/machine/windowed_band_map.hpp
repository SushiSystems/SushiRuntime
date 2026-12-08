/**************************************************************************/
/* windowed_band_map.hpp                                                  */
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
 * @file windowed_band_map.hpp
 * @brief Declares WindowedBandMap, the range map whose part is a band of units each holding a fixed window.
 * @author Mustafa Garip
 * @see modules/foundation/machine/README.md
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/machine/checked_count.hpp>
#include <SushiRuntime/machine/split_part.hpp>

namespace SushiRuntime
{
    /**
     * @brief Maps part [first, last) to one run of window bytes per unit, unit u's run starting at
     *        offset + u * pitch, such as a block of columns of the rows a part cuts.
     * @see modules/foundation/machine/README.md
     */
    struct WindowedBandMap
    {
        std::uint64_t offset = 0; /**< Offset of unit 0's window. */
        std::uint64_t pitch = 0;  /**< Bytes from one unit's window to the next unit's. */
        std::uint64_t window = 0; /**< Bytes of the window in each unit. */

        /** @brief Returns one run per unit of the part, none for an empty part. @pre part.begin <= part.end. */
        [[nodiscard]] constexpr ByteRuns region_of(const SplitPart& part) const noexcept
        {
            const std::uint64_t count = window == 0 ? 0 : part.end - part.begin;
            if (count == 0)
                return ByteRuns{};
            return ByteRuns{offset + part.begin * pitch, window, pitch, count};
        }

        /** @brief Returns whether every part of [0, @p extent) gives bytes that fit in 64 bits. */
        [[nodiscard]] constexpr bool fits(std::uint64_t extent) const noexcept
        {
            return product_fits(extent, pitch) && sum_fits(offset, extent * pitch) &&
                   sum_fits(offset + extent * pitch, window);
        }

        /** @brief Returns whether every field is equal. */
        [[nodiscard]] constexpr bool operator==(const WindowedBandMap& other) const noexcept
        {
            return offset == other.offset && pitch == other.pitch && window == other.window;
        }

        /** @brief Returns whether a field differs. */
        [[nodiscard]] constexpr bool operator!=(const WindowedBandMap& other) const noexcept
        {
            return !(*this == other);
        }
    };
} // namespace SushiRuntime
