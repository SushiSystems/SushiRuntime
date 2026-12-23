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
         * @brief Counts the tasks submitted for a run, wakes a waiter when the last one leaves and
         *        makes a call when the run has ended.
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
                 * @brief Names the call the retire that ends the next run makes, after wait() is
                 *        woken; null removes it.
                 * @pre No task is counted; the call must not throw.
                 */
                void set_drain_call(void (*call)(void* owner) noexcept, void* owner) noexcept
                {
                    drain_call_ = call;
                    drain_owner_ = owner;
                }

                /**
                 * @brief Marks the calling task as the last of the run, which ends when the latch
                 *        next empties.
                 * @pre The caller is counted, and no task of the run is added after the call.
                 */
                void close() noexcept
                {
                    inflight_.fetch_add(K_CLOSED, std::memory_order_relaxed);
                }

                /**
                 * @brief Counts one task out of the run, wakes wait() on the last one and makes
                 *        the drain call when the run was closed.
                 */
                void retire() noexcept
                {
                    // Read while the caller is counted, so the next run's call is not made here.
                    void (*const call)(void* owner) noexcept = drain_call_;
                    void* const owner = drain_owner_;
                    const long long counted = inflight_.fetch_sub(1, std::memory_order_acq_rel);
                    const bool ended = counted == K_CLOSED + 1;
                    if (!ended && counted != 1)
                        return;
                    if (ended)
                        inflight_.fetch_sub(K_CLOSED, std::memory_order_release);
                    // The empty lock orders this wake after a waiter's predicate read.
                    {
                        std::lock_guard<std::mutex> lock(mutex_);
                    }
                    drained_.notify_all();
                    if (ended && call != nullptr)
                        call(owner);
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
                /// @brief Added to the count by close(); above any number of tasks.
                static constexpr long long K_CLOSED = 1LL << 40;

                /// @brief Tasks submitted for the run and not yet reaped, plus K_CLOSED once closed.
                std::atomic<long long> inflight_{0};

                /// @brief Guards the wait predicate against a lost wakeup.
                std::mutex mutex_;

                /// @brief Signalled when inflight_ reaches zero.
                std::condition_variable drained_;
                /// @brief Made when a closed run ends; null for none.
                void (*drain_call_)(void* owner) noexcept = nullptr;
                /// @brief Handed to drain_call_.
                void* drain_owner_ = nullptr;
        };

    } // namespace Scheduler
} // namespace SushiRuntime
