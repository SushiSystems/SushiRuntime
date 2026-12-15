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

#include <cstdint>

namespace GraphRuntimes
{
    /**
     * @brief Says whether a rebuild iteration may keep what the previous iteration built, or
     *        times the recording of what it built.
     */
    enum class RebuildVariant : std::uint8_t
    {
        Reuse,   /**< The same graph is recorded; a runtime may keep its plan or executable. */
        Rebuild, /**< The plan or executable is built from nothing every iteration. */
        Record   /**< As Rebuild; the first replayed step is timed against the second. */
    };

    /** @brief Returns the name a variant has in the CSV. */
    [[nodiscard]] inline const char* rebuild_variant_name(RebuildVariant variant) noexcept
    {
        switch (variant)
        {
            case RebuildVariant::Reuse:
                return "reuse";
            case RebuildVariant::Rebuild:
                return "rebuild";
            case RebuildVariant::Record:
                break;
        }
        return "record";
    }
} // namespace GraphRuntimes
