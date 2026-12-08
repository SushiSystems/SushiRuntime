/**************************************************************************/
/* part_cost.hpp                                                          */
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
 * @file part_cost.hpp
 * @brief Declares PartCost, the operations and moved bytes of one part of a split.
 * @author Mustafa Garip
 * @see modules/foundation/machine/README.md
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/machine/cost_term.hpp>
#include <SushiRuntime/machine/split_part.hpp>

namespace SushiRuntime
{
    /**
     * @brief Holds what one part of a split costs: its operations and the bytes it moves, each a
     *        CostTerm of the part's range.
     *
     * A cost whose terms are all zero states nothing; the partitioner then prices a part by its
     * share of the node's NodeCost.
     * @see modules/foundation/machine/README.md
     */
    struct PartCost
    {
        CostTerm operations; /**< Operations of a part. */
        CostTerm bytes;      /**< Bytes a part reads and writes. */

        /** @brief Returns the operations of @p part. */
        [[nodiscard]] constexpr std::uint64_t operations_of(const SplitPart& part) const noexcept
        {
            return operations.value_of(part);
        }

        /** @brief Returns the bytes @p part moves. */
        [[nodiscard]] constexpr std::uint64_t bytes_of(const SplitPart& part) const noexcept
        {
            return bytes.value_of(part);
        }

        /** @brief Returns whether every count of every part of [0, @p extent) fits in 64 bits. */
        [[nodiscard]] constexpr bool fits(std::uint64_t extent) const noexcept
        {
            return operations.fits(extent) && bytes.fits(extent);
        }

        /** @brief Returns whether any term is not zero. */
        [[nodiscard]] constexpr bool is_stated() const noexcept
        {
            return !operations.is_zero() || !bytes.is_zero();
        }

        /** @brief Returns whether every field is equal. */
        [[nodiscard]] constexpr bool operator==(const PartCost& other) const noexcept
        {
            return operations == other.operations && bytes == other.bytes;
        }

        /** @brief Returns whether a field differs. */
        [[nodiscard]] constexpr bool operator!=(const PartCost& other) const noexcept
        {
            return !(*this == other);
        }
    };
} // namespace SushiRuntime
