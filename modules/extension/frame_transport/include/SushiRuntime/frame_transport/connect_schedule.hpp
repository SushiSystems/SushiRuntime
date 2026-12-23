/**************************************************************************/
/* connect_schedule.hpp                                                   */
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
 * @file connect_schedule.hpp
 * @brief Declares ConnectSchedule, which decides when a worker tries its master again.
 * @author Mustafa Garip
 * @see modules/extension/frame_transport/README.md
 */

#pragma once

#include <chrono>
#include <cstdint>
#include <optional>

#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Holds the limits a ConnectSchedule keeps.
         */
        struct ConnectScheduleOptions
        {
            /** @brief Bounds the time to the first connection; 0 sets no bound. */
            std::chrono::milliseconds connect_timeout{0};

            /** @brief Bounds how long an endpoint that was connected before is only refused. */
            std::chrono::milliseconds refusal_limit{60000};

            /** @brief Tries again after a connection is lost; false ends at the first loss. */
            bool reconnect = true;

            /** @brief Holds the first wait; each later one is twice as long, up to the ceiling. */
            std::chrono::milliseconds backoff_initial{100};

            /** @brief Holds the longest wait between two attempts. */
            std::chrono::milliseconds backoff_ceiling{5000};
        };

        /**
         * @brief Says how long a worker's endpoint waits before it tries its master again.
         *
         * The endpoint makes the attempts and reports each one with the time on its own clock; the
         * schedule keeps the backoff and the limit. One thread uses it.
         */
        class SUSHIRUNTIME_API ConnectSchedule final
        {
            public:
                /** @brief Builds a schedule for an endpoint that starts at @p now_ns. */
                ConnectSchedule(const ConnectScheduleOptions& options,
                                std::uint64_t now_ns) noexcept;

                /** @brief Records an attempt that connected and proved the secret. */
                void on_connected(std::uint64_t now_ns) noexcept;

                /**
                 * @brief Records an attempt that found no master, or none that answered in time.
                 *
                 * The last wait before the limit ends just after it, so the endpoint gives up on
                 * time.
                 * @return The wait before the next attempt; nothing once the limit has passed.
                 */
                [[nodiscard]] std::optional<std::chrono::milliseconds>
                on_failed(std::uint64_t now_ns) noexcept;

                /**
                 * @brief Records an attempt the other end answered wrongly, which anyone can fake.
                 * @return The wait before the next attempt; nothing for an endpoint that never
                 *         connected, nor once every attempt of refusal_limit was refused.
                 */
                [[nodiscard]] std::optional<std::chrono::milliseconds>
                on_refused(std::uint64_t now_ns) noexcept;

                /**
                 * @brief Records the loss of the connection.
                 *
                 * A connection that lasted as long as the longest wait starts the backoff over; one
                 * that ended sooner keeps it.
                 * @return The wait before the next attempt; nothing while reconnecting is off.
                 */
                [[nodiscard]] std::optional<std::chrono::milliseconds>
                on_lost(std::uint64_t now_ns) noexcept;

                /** @brief Returns the attempts made since the backoff last started over. */
                [[nodiscard]] std::uint64_t attempts() const noexcept;

            private:
                /** @brief Returns the wait that is due and doubles the next one. */
                [[nodiscard]] std::chrono::milliseconds take_backoff() noexcept;

                /// @brief The limits the schedule keeps.
                ConnectScheduleOptions options_;

                /// @brief When the endpoint started.
                std::uint64_t started_ns_;

                /// @brief When the newest connection opened.
                std::uint64_t connected_ns_ = 0;

                /// @brief When the refusals began that nothing has interrupted since.
                std::optional<std::uint64_t> refused_since_ns_;

                /// @brief The wait the next failure or loss gets.
                std::chrono::milliseconds backoff_;

                /// @brief The attempts made since the backoff last started over.
                std::uint64_t attempts_ = 0;

                /// @brief Set by the first connection; the limit then no longer applies.
                bool was_connected_ = false;
        };
    } // namespace Distributed
} // namespace SushiRuntime
