/**************************************************************************/
/* byte_runs.hpp                                                          */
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
 * @file byte_runs.hpp
 * @brief Declares ByteRuns, the bytes of one operand a part touches, as equal runs at a fixed stride.
 * @author Mustafa Garip
 * @see modules/foundation/machine/README.md
 */

#pragma once

#include <cstdint>

namespace SushiRuntime
{
    /**
     * @brief Names run_count runs of run_length bytes each, the first at start and each next one
     *        run_stride bytes after the one before, all offsets from the operand's first byte.
     *
     * A contiguous region is one run; no run touches nothing.
     * @see modules/foundation/machine/README.md
     */
    struct ByteRuns
    {
        std::uint64_t start = 0;      /**< Offset of the first run. */
        std::uint64_t run_length = 0; /**< Bytes in each run. */
        std::uint64_t run_stride = 0; /**< Bytes from the start of one run to the start of the next. */
        std::uint64_t run_count = 0;  /**< How many runs there are. */

        /** @brief Returns the bytes of every run, summed. */
        [[nodiscard]] constexpr std::uint64_t bytes() const noexcept
        {
            return run_length * run_count;
        }

        /** @brief Returns the offset of run @p run. @pre run is below run_count. */
        [[nodiscard]] constexpr std::uint64_t run_start(std::uint64_t run) const noexcept
        {
            return start + run * run_stride;
        }

        /** @brief Returns whether every field is equal. */
        [[nodiscard]] constexpr bool operator==(const ByteRuns& other) const noexcept
        {
            return start == other.start && run_length == other.run_length &&
                   run_stride == other.run_stride && run_count == other.run_count;
        }

        /** @brief Returns whether a field differs. */
        [[nodiscard]] constexpr bool operator!=(const ByteRuns& other) const noexcept
        {
            return !(*this == other);
        }
    };
} // namespace SushiRuntime
