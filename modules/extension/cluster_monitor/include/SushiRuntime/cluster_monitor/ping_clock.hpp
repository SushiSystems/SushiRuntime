/**************************************************************************/
/* ping_clock.hpp                                                         */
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
 * @file ping_clock.hpp
 * @brief Declares the token of a PING and the round trip a PONG measures with it.
 * @author Mustafa Garip
 * @see modules/extension/cluster_monitor/README.md
 */

#pragma once

#include <algorithm>
#include <cstdint>
#include <limits>

#include <SushiRuntime/core/clock.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Returns the token of a PING sent at this instant: the clock in microseconds.
         *
         * Only a caller of the same clock can measure it.
         */
        [[nodiscard]] inline std::uint64_t make_ping_token(const Clock& clock) noexcept
        {
            constexpr std::uint64_t nanoseconds_per_microsecond = 1000;
            return static_cast<std::uint64_t>(clock.now_ns()) / nanoseconds_per_microsecond;
        }

        /**
         * @brief Returns the microseconds since a token was made, as a PONG reports them.
         * @param token What make_ping_token() returned for the same clock.
         * @return 0 for a token from the future; the largest u32 for a longer round trip.
         */
        [[nodiscard]] inline std::uint32_t ping_round_trip_micros(const Clock& clock,
                                                                  std::uint64_t token) noexcept
        {
            const std::uint64_t now = make_ping_token(clock);
            const std::uint64_t elapsed = now >= token ? now - token : 0;
            const std::uint64_t upper = std::numeric_limits<std::uint32_t>::max();
            return static_cast<std::uint32_t>(std::min(elapsed, upper));
        }
    } // namespace Distributed
} // namespace SushiRuntime
