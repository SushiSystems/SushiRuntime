/**************************************************************************/
/* split_join.hpp                                                         */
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
 * @file split_join.hpp
 * @brief Declares JoinKind and SplitJoin, how the parts of a split node are joined.
 * @author Mustafa Garip
 * @see modules/foundation/machine/README.md
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/core/operation_id.hpp>

namespace SushiRuntime
{
    /** @brief Names how the parts of a split node are joined. */
    enum class JoinKind : std::uint8_t
    {
        None, /**< The parts write disjoint bytes and need no join. */
        Fold  /**< A registered operation folds the parts' partial results, in ascending range order. */
    };

    /**
     * @brief Holds the join of a split: its kind and, for JoinKind::Fold, the operation that folds.
     * @see modules/foundation/machine/README.md
     */
    struct SplitJoin
    {
        JoinKind kind = JoinKind::None; /**< How the parts are joined. */
        OperationID fold = {};          /**< The registered fold operation; names none for JoinKind::None. */

        /** @brief Returns whether every field is equal. */
        [[nodiscard]] constexpr bool operator==(const SplitJoin& other) const noexcept
        {
            return kind == other.kind && fold == other.fold;
        }

        /** @brief Returns whether a field differs. */
        [[nodiscard]] constexpr bool operator!=(const SplitJoin& other) const noexcept
        {
            return !(*this == other);
        }
    };
} // namespace SushiRuntime
