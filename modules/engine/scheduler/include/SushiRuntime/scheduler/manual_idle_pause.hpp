/**************************************************************************/
/* manual_idle_pause.hpp                                                  */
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
 * @file manual_idle_pause.hpp
 * @brief Declares ManualIdlePause, the IdlePause that lasts until a caller ends it.
 * @author Mustafa Garip
 * @see modules/engine/scheduler/README.md
 */

#pragma once

#include <condition_variable>
#include <cstddef>
#include <functional>
#include <mutex>

#include <SushiRuntime/scheduler/idle_pause.hpp>

namespace SushiRuntime
{
    namespace Internal::Scheduler
    {
        /**
         * @brief Pauses each worker until it is woken, and counts the pauses and the wakes.
         *
         * No time ends a pause, so a worker that goes on was woken.
         */
        class ManualIdlePause final : public IdlePause
        {
            public:
                void enter(const std::function<bool()>& has_work) override
                {
                    std::unique_lock<std::mutex> lock(mutex_);
                    if (has_work())
                        return;
                    ++pauses_entered_;
                    ++paused_;
                    changed_.notify_all();
                    changed_.wait(lock, [this]() { return ended_ > 0; });
                    --ended_;
                    --paused_;
                }

                void wake_one() noexcept override
                {
                    const std::lock_guard<std::mutex> lock(mutex_);
                    ++wakes_;
                    if (ended_ < paused_)
                        ++ended_;
                    changed_.notify_all();
                }

                void wake_all() noexcept override
                {
                    const std::lock_guard<std::mutex> lock(mutex_);
                    ++wakes_;
                    ended_ = paused_;
                    changed_.notify_all();
                }

                /** @brief Blocks until @p count pauses have been entered in all. */
                void wait_for_pauses(std::size_t count)
                {
                    std::unique_lock<std::mutex> lock(mutex_);
                    changed_.wait(lock, [this, count]() { return pauses_entered_ >= count; });
                }

                /** @brief Returns how many calls of wake_one() and wake_all() were made. */
                [[nodiscard]] std::size_t wakes() const
                {
                    const std::lock_guard<std::mutex> lock(mutex_);
                    return wakes_;
                }

            private:
                /// @brief Guards every count below.
                mutable std::mutex mutex_;
                /// @brief Signals every change of a count.
                std::condition_variable changed_;
                /// @brief Pauses entered since the start.
                std::size_t pauses_entered_ = 0;
                /// @brief Workers inside enter() that were told of no work.
                std::size_t paused_ = 0;
                /// @brief Paused workers that may go on; never above paused_.
                std::size_t ended_ = 0;
                /// @brief Calls of wake_one() and wake_all().
                std::size_t wakes_ = 0;
        };
    } // namespace Internal::Scheduler
} // namespace SushiRuntime
