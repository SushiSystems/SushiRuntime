/**************************************************************************/
/* connect_schedule.cpp                                                   */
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
 * @file connect_schedule.cpp
 * @brief Defines ConnectSchedule: the doubling wait, its two limits and the fresh start.
 * @author Mustafa Garip
 * @see modules/extension/frame_transport/README.md
 */

#include <SushiRuntime/frame_transport/connect_schedule.hpp>

#include <algorithm>

namespace SushiRuntime
{
    namespace Distributed
    {
        ConnectSchedule::ConnectSchedule(const ConnectScheduleOptions& options,
                                         std::uint64_t now_ns) noexcept
            : options_(options), started_ns_(now_ns), backoff_(options.backoff_initial)
        {

        }

        void ConnectSchedule::on_connected(std::uint64_t now_ns) noexcept
        {
            ++attempts_;
            was_connected_ = true;
            connected_ns_ = now_ns;
            refused_since_ns_.reset();
        }

        std::optional<std::chrono::milliseconds>
        ConnectSchedule::on_failed(std::uint64_t now_ns) noexcept
        {
            ++attempts_;
            refused_since_ns_.reset();
            const std::chrono::milliseconds wait = take_backoff();
            if (was_connected_ || options_.connect_timeout.count() <= 0)
                return wait;

            const std::chrono::nanoseconds elapsed(now_ns - started_ns_);
            if (elapsed >= options_.connect_timeout)
                return std::nullopt;
            const std::chrono::milliseconds left =
                std::chrono::duration_cast<std::chrono::milliseconds>(options_.connect_timeout -
                                                                      elapsed);
            return std::min(wait, left + std::chrono::milliseconds(1));
        }

        std::optional<std::chrono::milliseconds>
        ConnectSchedule::on_refused(std::uint64_t now_ns) noexcept
        {
            ++attempts_;
            if (!was_connected_)
                return std::nullopt;

            if (!refused_since_ns_.has_value())
                refused_since_ns_ = now_ns;
            const std::chrono::nanoseconds refused_for(now_ns - *refused_since_ns_);
            if (refused_for >= options_.refusal_limit)
                return std::nullopt;
            return take_backoff();
        }

        std::optional<std::chrono::milliseconds>
        ConnectSchedule::on_lost(std::uint64_t now_ns) noexcept
        {
            if (!options_.reconnect)
                return std::nullopt;

            const std::chrono::nanoseconds lasted(now_ns - connected_ns_);
            if (lasted >= options_.backoff_ceiling)
            {
                attempts_ = 0;
                backoff_ = options_.backoff_initial;
            }
            return take_backoff();
        }

        std::uint64_t ConnectSchedule::attempts() const noexcept
        {
            return attempts_;
        }

        std::chrono::milliseconds ConnectSchedule::take_backoff() noexcept
        {
            const std::chrono::milliseconds due = backoff_;
            backoff_ = std::min(backoff_ * 2, options_.backoff_ceiling);
            return due;
        }
    } // namespace Distributed
} // namespace SushiRuntime
