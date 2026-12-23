/**************************************************************************/
/* timed_idle_pause.hpp                                                   */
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
 * @file timed_idle_pause.hpp
 * @brief Declares TimedIdlePause, the IdlePause that is over after a fixed time.
 * @author Mustafa Garip
 * @see modules/engine/scheduler/README.md
 */

#pragma once

#include <chrono>
#include <condition_variable>
#include <functional>
#include <mutex>

#include <SushiRuntime/scheduler/idle_pause.hpp>

namespace SushiRuntime
{
    namespace Internal::Scheduler
    {
        /**
         * @brief Pauses a worker for a fixed time that a wake cuts short.
         * @see modules/engine/scheduler/README.md
         */
        class TimedIdlePause final : public IdlePause
        {
            public:
                /** @brief Builds a pause that is over after @p length. */
                explicit TimedIdlePause(std::chrono::microseconds length) noexcept : length_(length)
                {

                }

                void enter(const std::function<bool()>& has_work) override
                {
                    std::unique_lock<std::mutex> lock(mutex_);
                    if (!has_work())
                        woken_.wait_for(lock, length_);
                }

                void wake_one() noexcept override
                {
                    order_after_the_last_look();
                    woken_.notify_one();
                }

                void wake_all() noexcept override
                {
                    order_after_the_last_look();
                    woken_.notify_all();
                }

            private:
                /** @brief Returns once a worker that was told of no work is blocked. */
                void order_after_the_last_look() noexcept
                {
                    const std::lock_guard<std::mutex> lock(mutex_);
                }

                /// @brief How long a pause that nobody ends lasts.
                std::chrono::microseconds length_;
                /// @brief Held from the question to the block, so no wake falls between them.
                std::mutex mutex_;
                /// @brief Wakes the paused workers.
                std::condition_variable woken_;
        };
    } // namespace Internal::Scheduler
} // namespace SushiRuntime
