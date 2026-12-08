/**************************************************************************/
/* split_progress.hpp                                                     */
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
 * @file split_progress.hpp
 * @brief Declares SplitProgress, the count of a split node's outstanding shares and the parts it must run again.
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <vector>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        /**
         * @brief Counts the shares of one dispatch of a split node that have not ended, and holds the parts a worker
         *        gave back for this machine to run.
         *
         * A share is the node's polled event, or one part on a worker. The share that ends last completes the node.
         * @see modules/engine/task/README.md
         */
        class SplitProgress
        {
            public:
                /** @brief Starts a dispatch with one share outstanding: the node's polled event. */
                void open() noexcept
                {
                    outstanding_.store(1, std::memory_order_release);
                }

                /** @brief Adds the share of one part a worker runs; called before the part can end. */
                void add_remote() noexcept
                {
                    outstanding_.fetch_add(1, std::memory_order_acq_rel);
                }

                /**
                 * @brief Ends one share and returns whether it was the last; with no share outstanding, as for a
                 *        node reaped without a dispatch, ends nothing and returns true.
                 */
                [[nodiscard]] bool arrive() noexcept
                {
                    std::uint32_t outstanding = outstanding_.load(std::memory_order_acquire);
                    while (outstanding != 0)
                    {
                        if (outstanding_.compare_exchange_weak(outstanding, outstanding - 1, std::memory_order_acq_rel,
                                                               std::memory_order_acquire))
                            return outstanding == 1;
                    }
                    return true;
                }

                /** @brief Queues part @p part for this machine to run; its share stays outstanding until that run ends. */
                void queue_rerun(std::size_t part)
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    reruns_.push_back(part);
                    has_reruns_.store(true, std::memory_order_release);
                }

                /** @brief Returns whether a part waits to be run on this machine; reads an atomic. */
                [[nodiscard]] bool has_reruns() const noexcept
                {
                    return has_reruns_.load(std::memory_order_acquire);
                }

                /** @brief Removes and returns the oldest part waiting to run on this machine, or nothing. */
                [[nodiscard]] std::optional<std::size_t> take_rerun()
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (reruns_.empty())
                        return std::nullopt;
                    const std::size_t part = reruns_.front();
                    reruns_.erase(reruns_.begin());
                    has_reruns_.store(!reruns_.empty(), std::memory_order_release);
                    return part;
                }

            private:
                /// @brief Shares of the current dispatch not yet ended.
                std::atomic<std::uint32_t> outstanding_{0};

                /// @brief Whether reruns_ holds a part; read without the lock.
                std::atomic<bool> has_reruns_{false};

                /// @brief Guards reruns_.
                mutable std::mutex mutex_;

                /// @brief Parts given back by a worker, oldest first.
                std::vector<std::size_t> reruns_;
        };
    } // namespace Internal::Graph
} // namespace SushiRuntime
