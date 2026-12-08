/**************************************************************************/
/* range_map.hpp                                                          */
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
 * @file range_map.hpp
 * @brief Declares RangeMap, the bytes of one operand each part of a split touches, as data.
 * @author Mustafa Garip
 * @see modules/foundation/machine/README.md
 */

#pragma once

#include <variant>

#include <SushiRuntime/machine/band_map.hpp>
#include <SushiRuntime/machine/bounded_band_map.hpp>
#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/machine/panel_map.hpp>
#include <SushiRuntime/machine/split_part.hpp>
#include <SushiRuntime/machine/whole_map.hpp>
#include <SushiRuntime/machine/windowed_band_map.hpp>

namespace SushiRuntime
{
    /**
     * @brief Holds one form of a closed set, each a few integers with its own region_of().
     *
     * A new form is a new alternative of Form; nothing that reads a map branches on the form.
     * @see modules/foundation/machine/README.md
     */
    struct RangeMap
    {
        /** @brief The forms a map may take. */
        using Form = std::variant<WholeMap, BandMap, WindowedBandMap, PanelMap, BoundedBandMap>;

        Form form; /**< The form and its integers; a default map is a WholeMap of no bytes. */

        /** @brief Returns the bytes of the operand @p part touches. @pre part.begin <= part.end. */
        [[nodiscard]] ByteRuns region_of(const SplitPart& part) const noexcept
        {
            return std::visit([&part](const auto& mapped) { return mapped.region_of(part); }, form);
        }

        /** @brief Returns whether every part of [0, @p extent) gives bytes that fit in 64 bits. */
        [[nodiscard]] bool fits(std::uint64_t extent) const noexcept
        {
            return std::visit([extent](const auto& mapped) { return mapped.fits(extent); }, form);
        }

        /** @brief Returns whether both maps hold the same form with equal integers. */
        [[nodiscard]] bool operator==(const RangeMap& other) const noexcept
        {
            return form == other.form;
        }

        /** @brief Returns whether the forms or an integer differ. */
        [[nodiscard]] bool operator!=(const RangeMap& other) const noexcept
        {
            return !(*this == other);
        }
    };
} // namespace SushiRuntime
