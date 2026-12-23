/**************************************************************************/
/* wait_limit.hpp                                                         */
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
 * @file wait_limit.hpp
 * @brief Declares WaitLimit, which counts down the time a wait in several parts may take.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#pragma once

#include <algorithm>
#include <chrono>
#include <climits>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace Detail
        {
            /** @brief Counts down from its construction. */
            class WaitLimit final
            {
                public:
                    /** @param timeout A negative one never runs out; one above a year is a year. */
                    explicit WaitLimit(std::chrono::milliseconds timeout) noexcept
                        : timeout_(std::min(timeout, K_LONGEST)), end_(Clock::now() + timeout_)
                    {

                    }

                    /** @brief Returns the time left: 0 at the end, or the negative timeout. */
                    [[nodiscard]] std::chrono::milliseconds left() const noexcept
                    {
                        if (timeout_.count() < 0)
                            return timeout_;
                        const auto left = std::chrono::duration_cast<std::chrono::milliseconds>(
                            end_ - Clock::now());
                        return std::max(left, std::chrono::milliseconds(0));
                    }

                private:
                    using Clock = std::chrono::steady_clock;

                    /// @brief Bounds the time, so that adding it to the clock cannot overflow.
                    static constexpr std::chrono::milliseconds K_LONGEST = std::chrono::hours(8760);

                    /// @brief The time given to the constructor.
                    std::chrono::milliseconds timeout_;

                    /// @brief The end of that time; it means nothing for a negative one.
                    Clock::time_point end_;
            };

            /** @brief Returns a time as poll() takes it: -1 for a negative one, 24 days at most. */
            [[nodiscard]] inline int to_poll_time(std::chrono::milliseconds time) noexcept
            {
                return static_cast<int>(
                    std::clamp<std::chrono::milliseconds::rep>(time.count(), -1, INT_MAX));
            }
        } // namespace Detail
    } // namespace Distributed
} // namespace SushiRuntime
