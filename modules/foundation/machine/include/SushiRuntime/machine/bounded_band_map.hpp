/**************************************************************************/
/* bounded_band_map.hpp                                                   */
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
 * @file bounded_band_map.hpp
 * @brief Declares BoundedBandMap, the range map whose part is a band of units cut at the operand's end.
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
     * @brief Maps part [first, last) to the bytes [offset + first * stride, offset + last * stride),
     *        cut at end, such as the leaves of a fold whose last leaf is short.
     * @see modules/foundation/machine/README.md
     */
    struct BoundedBandMap
    {
        std::uint64_t offset = 0; /**< Offset of unit 0 of the axis. */
        std::uint64_t stride = 0; /**< Bytes of one unit of the axis. */
        std::uint64_t end = 0;    /**< The byte no part reaches: one past the operand's last byte. */

        /** @brief Returns one run of the part's units cut at end, or no run when nothing is left. @pre part.begin <= part.end. */
        [[nodiscard]] constexpr ByteRuns region_of(const SplitPart& part) const noexcept
        {
            const std::uint64_t start = offset + part.begin * stride;
            const std::uint64_t stop = offset + part.end * stride;
            const std::uint64_t cut = stop < end ? stop : end;
            if (cut <= start)
                return ByteRuns{};
            const std::uint64_t length = cut - start;
            return ByteRuns{start, length, length, 1};
        }

        /** @brief Returns whether every part of [0, @p extent) gives bytes that fit in 64 bits. */
        [[nodiscard]] constexpr bool fits(std::uint64_t extent) const noexcept
        {
            return product_fits(extent, stride) && sum_fits(offset, extent * stride);
        }

        /** @brief Returns whether every field is equal. */
        [[nodiscard]] constexpr bool operator==(const BoundedBandMap& other) const noexcept
        {
            return offset == other.offset && stride == other.stride && end == other.end;
        }

        /** @brief Returns whether a field differs. */
        [[nodiscard]] constexpr bool operator!=(const BoundedBandMap& other) const noexcept
        {
            return !(*this == other);
        }
    };
} // namespace SushiRuntime
