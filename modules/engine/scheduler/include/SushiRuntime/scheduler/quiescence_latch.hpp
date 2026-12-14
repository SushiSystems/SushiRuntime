/**************************************************************************/
/* quiescence_latch.hpp                                                   */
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
 * @file quiescence_latch.hpp
 * @brief Declares QuiescenceLatch, the count of tasks a run has not yet reaped.
 * @author Mustafa Garip
 * @see modules/engine/scheduler/README.md
 */

#pragma once

#include <atomic>
#include <condition_variable>
#include <cstddef>
#include <mutex>

namespace SushiRuntime
{
    namespace Internal::Scheduler
    {
        /**
         * @brief Counts the tasks submitted for a run and wakes a waiter when the last one leaves.
         * @see modules/engine/scheduler/README.md
         */
        class QuiescenceLatch final
        {
            public:
                QuiescenceLatch() = default;
                QuiescenceLatch(const QuiescenceLatch&) = delete;
                QuiescenceLatch& operator=(const QuiescenceLatch&) = delete;
                QuiescenceLatch(QuiescenceLatch&&) = delete;
                QuiescenceLatch& operator=(QuiescenceLatch&&) = delete;
                ~QuiescenceLatch() = default;

                /**
                 * @brief Counts tasks that entered the run.
                 * @param count Called before a worker can reach any of them.
                 */
                void add(std::size_t count = 1) noexcept
                {
                    inflight_.fetch_add(static_cast<long long>(count), std::memory_order_relaxed);
                }

                /**
                 * @brief Names a call made on the thread that retires the last task, after wait()
                 *        is woken; null removes it.
                 * @pre No task is counted; the call must not throw.
                 */
                void set_drain_call(void (*call)(void* owner) noexcept, void* owner) noexcept
                {
                    drain_call_ = call;
                    drain_owner_ = owner;
                }

                /** @brief Counts one task out of the run, wakes wait() and makes the drain call on the last one. */
                void retire() noexcept
                {
                    if (inflight_.fetch_sub(1, std::memory_order_acq_rel) == 1)
                    {
                        // The empty lock orders this wake after a waiter's predicate read.
                        {
                            std::lock_guard<std::mutex> lock(mutex_);
                        }
                        drained_.notify_all();
                        if (drain_call_ != nullptr)
                            drain_call_(drain_owner_);
                    }
                }

                /** @brief Blocks until every counted task has retired. */
                void wait()
                {
                    std::unique_lock<std::mutex> lock(mutex_);
                    drained_.wait(lock, [this]
                    {
                        return inflight_.load(std::memory_order_acquire) <= 0;
                    });
                }

            private:
                /// @brief Tasks submitted for the run and not yet reaped.
                std::atomic<long long> inflight_{0};

                /// @brief Guards the wait predicate against a lost wakeup.
                std::mutex mutex_;

                /// @brief Signalled when inflight_ reaches zero.
                std::condition_variable drained_;
                /// @brief Made when inflight_ reaches zero; null for none.
                void (*drain_call_)(void* owner) noexcept = nullptr;
                /// @brief Handed to drain_call_.
                void* drain_owner_ = nullptr;
        };

    } // namespace Scheduler
} // namespace SushiRuntime
