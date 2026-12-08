/**************************************************************************/
/* cost_term.hpp                                                          */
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
 * @file cost_term.hpp
 * @brief Declares CostTerm, one count a part of a split costs, as a function of its range.
 * @author Mustafa Garip
 * @see modules/foundation/machine/README.md
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/machine/checked_count.hpp>
#include <SushiRuntime/machine/split_part.hpp>

namespace SushiRuntime
{
    /**
     * @brief Gives a non-empty part [first, last) the count fixed + linear * (last - first) plus
     *        slope * u summed over its units u, exact in integers; an empty part counts 0.
     *
     * The slope term prices trapezoid parts, such as rows of a triangle store, where unit u holds
     * u elements. A partition's parts sum to the whole part's count plus fixed per extra part.
     * @see modules/foundation/machine/README.md
     */
    struct CostTerm
    {
        std::uint64_t fixed = 0;  /**< Count every non-empty part pays once. */
        std::uint64_t linear = 0; /**< Count each unit of the part adds. */
        std::uint64_t slope = 0;  /**< Count unit u adds u times; 0 states no trapezoid term. */

        /** @brief Returns the count of @p part. @pre part.begin <= part.end. */
        [[nodiscard]] constexpr std::uint64_t value_of(const SplitPart& part) const noexcept
        {
            const std::uint64_t count = part.end - part.begin;
            if (count == 0)
                return 0;
            // The sum of first..last-1 is count * (first + last - 1) / 2; one factor is even.
            const std::uint64_t ends = part.begin + part.end - 1;
            const std::uint64_t units = count % 2 == 0 ? (count / 2) * ends : count * (ends / 2);
            return fixed + linear * count + slope * units;
        }

        /**
         * @brief Returns whether the count of every part of [0, @p extent) fits in 64 bits.
         *
         * The whole range [0, extent) counts the most, since no term is negative.
         */
        [[nodiscard]] constexpr bool fits(std::uint64_t extent) const noexcept
        {
            if (extent == 0)
                return true;
            const std::uint64_t half = extent % 2 == 0 ? extent / 2 : (extent - 1) / 2;
            const std::uint64_t other = extent % 2 == 0 ? extent - 1 : extent;
            if (!product_fits(half, other) || !product_fits(linear, extent) ||
                !product_fits(slope, half * other))
                return false;
            return sum_fits(fixed, linear * extent) && sum_fits(fixed + linear * extent, slope * half * other);
        }

        /** @brief Returns whether every term is zero. */
        [[nodiscard]] constexpr bool is_zero() const noexcept
        {
            return fixed == 0 && linear == 0 && slope == 0;
        }

        /** @brief Returns whether every field is equal. */
        [[nodiscard]] constexpr bool operator==(const CostTerm& other) const noexcept
        {
            return fixed == other.fixed && linear == other.linear && slope == other.slope;
        }

        /** @brief Returns whether a field differs. */
        [[nodiscard]] constexpr bool operator!=(const CostTerm& other) const noexcept
        {
            return !(*this == other);
        }
    };
} // namespace SushiRuntime
