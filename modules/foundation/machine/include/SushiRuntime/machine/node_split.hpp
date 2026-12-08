/**************************************************************************/
/* node_split.hpp                                                         */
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
 * @file node_split.hpp
 * @brief Declares NodeSplit, how a node states as data that it may run in parts.
 * @author Mustafa Garip
 * @see modules/foundation/machine/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/machine/operand_map.hpp>
#include <SushiRuntime/machine/part_cost.hpp>
#include <SushiRuntime/machine/split_join.hpp>

namespace SushiRuntime
{
    /** @brief Holds the most parameter words one NodeSplit carries; a split with more is refused. */
    inline constexpr std::size_t K_MAX_SPLIT_PARAMETERS = 32;

    /**
     * @brief States as data that a node may be cut along one axis into parts the runtime places.
     *
     * The runtime picks how many parts there are and where each runs; a registered operation runs
     * each part. Two splits are equal when every field is, so a node that states one is reused.
     * @see modules/foundation/machine/README.md
     */
    struct NodeSplit
    {
        std::uint32_t axis = 0;              /**< The axis to cut along, an index the consumer defines. */
        std::uint64_t extent = 0;            /**< Length of that axis; the parts cover [0, extent). */
        std::vector<OperandMap> reads;       /**< The bytes of each operand a part reads. */
        std::vector<OperandMap> writes;      /**< The bytes of each operand a part writes; parts write disjoint bytes. */
        OperationID operation = {};          /**< The registered operation that runs one part. */
        std::vector<std::uint64_t> parameters; /**< The scalars the operation reads beside its range, at most K_MAX_SPLIT_PARAMETERS. */
        std::uint64_t grain = 1;             /**< The unit a cut falls on; 1 allows any cut. */
        PartCost cost;                       /**< The operations and moved bytes of a part. */
        SplitJoin join;                      /**< How the parts are joined. */

        /** @brief Returns whether every field is equal. */
        [[nodiscard]] bool operator==(const NodeSplit& other) const noexcept
        {
            return axis == other.axis && extent == other.extent && reads == other.reads &&
                   writes == other.writes && operation == other.operation &&
                   parameters == other.parameters && grain == other.grain && cost == other.cost &&
                   join == other.join;
        }

        /** @brief Returns whether a field differs. */
        [[nodiscard]] bool operator!=(const NodeSplit& other) const noexcept
        {
            return !(*this == other);
        }
    };
} // namespace SushiRuntime
