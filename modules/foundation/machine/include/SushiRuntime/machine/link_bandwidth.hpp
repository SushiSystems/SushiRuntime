/**************************************************************************/
/* link_bandwidth.hpp                                                     */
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
 * @file link_bandwidth.hpp
 * @brief Declares K_MEASUREMENT_WEIGHT and weighted_bandwidth(), the smoothing of measured times and bandwidths.
 * @see modules/foundation/machine/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cmath>
#include <cstdint>

namespace SushiRuntime
{
    /** @brief Holds the share of the way each new measurement moves a smoothed value. */
    inline constexpr double K_MEASUREMENT_WEIGHT = 0.25;

    /**
     * @brief Returns the bandwidth weighted with one more transfer of bytes in seconds.
     *
     * The first transfer sets it and each later one moves it K_MEASUREMENT_WEIGHT of the way. A
     * transfer of no bytes or of a time that is not finite and positive changes nothing.
     * @param previous The weighted bandwidth so far; zero when none was measured.
     */
    [[nodiscard]] inline double weighted_bandwidth(double previous, std::uint64_t bytes, double seconds) noexcept
    {
        if (bytes == 0 || !std::isfinite(seconds) || !(seconds > 0.0))
            return previous;
        const double measured = static_cast<double>(bytes) / seconds;
        if (!(previous > 0.0))
            return measured;
        return previous + K_MEASUREMENT_WEIGHT * (measured - previous);
    }
} // namespace SushiRuntime
