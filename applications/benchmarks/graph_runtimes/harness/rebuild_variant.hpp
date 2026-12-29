/**************************************************************************/
/* rebuild_variant.hpp                                                    */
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
 * @file rebuild_variant.hpp
 * @brief Declares RebuildVariant, what a rebuild iteration keeps or times.
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include "workload_oracles.hpp"

namespace GraphRuntimes
{
    /**
     * @brief Says whether a rebuild iteration may keep what the previous iteration built, or
     *        times the recording of what it built.
     */
    enum class RebuildVariant : std::uint8_t
    {
        Reuse,   /**< The same graph is recorded; a runtime may keep its plan or executable. */
        Update,  /**< As Reuse, but every kernel captures another value than the time before. */
        Rebuild, /**< The plan or executable is built from nothing every iteration. */
        Record,  /**< As Rebuild; the first replayed step is timed against the second. */
        Handed   /**< The graph is kept; its first kernel hands the others the changed values. */
    };

    /** @brief Returns the name a variant has in the CSV. */
    [[nodiscard]] inline const char* rebuild_variant_name(RebuildVariant variant) noexcept
    {
        switch (variant)
        {
            case RebuildVariant::Reuse:
                return "reuse";
            case RebuildVariant::Update:
                return "update";
            case RebuildVariant::Rebuild:
                return "rebuild";
            case RebuildVariant::Record:
                return "record";
            case RebuildVariant::Handed:
                break;
        }
        return "handed";
    }

    /**
     * @brief Returns what every kernel of the chain adds in @p iteration: one, and under Update
     *        and Handed one and two in turn.
     */
    [[nodiscard]] inline std::int32_t chain_increment(RebuildVariant variant,
                                                      std::size_t iteration) noexcept
    {
        const bool changes =
            variant == RebuildVariant::Update || variant == RebuildVariant::Handed;
        return changes && iteration % 2 == 1 ? K_CHAIN_INCREMENT + 1 : K_CHAIN_INCREMENT;
    }
} // namespace GraphRuntimes
