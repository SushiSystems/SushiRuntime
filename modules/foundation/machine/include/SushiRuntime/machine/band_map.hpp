/**************************************************************************/
/* band_map.hpp                                                           */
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
 * @file band_map.hpp
 * @brief Declares BandMap, the range map whose part is one contiguous band of the operand.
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
     *        such as rows of a row-major matrix cut along its rows.
     * @see modules/foundation/machine/README.md
     */
    struct BandMap
    {
        std::uint64_t offset = 0; /**< Offset of unit 0 of the axis. */
        std::uint64_t stride = 0; /**< Bytes of one unit of the axis. */

        /** @brief Returns one run of the part's units, or no run for an empty part. @pre part.begin <= part.end. */
        [[nodiscard]] constexpr ByteRuns region_of(const SplitPart& part) const noexcept
        {
            const std::uint64_t length = (part.end - part.begin) * stride;
            if (length == 0)
                return ByteRuns{};
            return ByteRuns{offset + part.begin * stride, length, length, 1};
        }

        /** @brief Returns whether every part of [0, @p extent) gives bytes that fit in 64 bits. */
        [[nodiscard]] constexpr bool fits(std::uint64_t extent) const noexcept
        {
            return product_fits(extent, stride) && sum_fits(offset, extent * stride);
        }

        /** @brief Returns whether every field is equal. */
        [[nodiscard]] constexpr bool operator==(const BandMap& other) const noexcept
        {
            return offset == other.offset && stride == other.stride;
        }

        /** @brief Returns whether a field differs. */
        [[nodiscard]] constexpr bool operator!=(const BandMap& other) const noexcept
        {
            return !(*this == other);
        }
    };
} // namespace SushiRuntime
