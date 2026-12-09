/**************************************************************************/
/* event_polling.hpp                                                      */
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
 * @file event_polling.hpp
 * @brief Declares EventPolling, which polls SYCL events and releases completed tasks.
 * @author Mustafa Garip
 * @see modules/engine/scheduler/README.md
 */

#pragma once

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <thread>
#include <utility>
#include <vector>
#include <sycl/sycl.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/report/node_event_record.hpp>
#include <SushiRuntime/scheduler/event_readiness.hpp>
#include <SushiRuntime/scheduler/quiescence_latch.hpp>
#include <SushiRuntime/scheduler/sycl_event_readiness.hpp>
#include <SushiRuntime/sycl/error_translation.hpp>
#include <SushiRuntime/task/node_widths.hpp>
#include <SushiRuntime/task/ready_sink.hpp>
#include <SushiRuntime/task/task.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph { class OffloadCoordinator; struct Node; }
    namespace Internal::Observability { class ProfilingLedger; }

    namespace Internal::Scheduler
    {
        class PartLedger;

        /**
         * @brief Polls hardware events in a lock-free manner.
         */
        class SUSHIRUNTIME_API EventPolling
        {
            public:
                /** @brief Structure to link a SYCL event with a graph node or task. */
                struct PolledEvent
                {
                    sycl::event event;
                    SushiRuntime::Internal::Scheduler::Task* task = nullptr;
                    /**
                     * @brief Marks synchronous host work as already complete.
                     * @see modules/engine/scheduler/README.md
                     */
                    bool ready = false;

                    /**
                     * @brief Tells whether event is a real SYCL event, cached at push time.
                     * @see modules/engine/scheduler/README.md
                     */
                    bool has_event = false;

                    /**
                     * @brief Tells whether the task's work ran to its end; false when skipped or thrown.
                     * @see modules/engine/scheduler/README.md
                     */
                    bool executed = true;

                    /** @brief Run step this dispatch belongs to, captured by the submitting worker. */
                    std::uint32_t step = 0;

                    /** @brief The dispatched node's widths, snapshotted where the event is armed. */
                    SushiRuntime::Internal::Graph::NodeWidths widths{};

                    /** @brief The events the task's body handed over, when it handed over any. */
                    std::vector<sycl::event> handed_over{};

                    /** @brief Device whose queue the dispatch went to, or K_HOST_DEVICE_INDEX. */
                    std::uint32_t device_index = K_HOST_DEVICE_INDEX;

                    /** @brief Profiler thread index of the thread that submitted the dispatch; 0 when unknown. */
                    std::uint32_t submit_thread = 0;

                    /** @brief Steady reading taken before the dispatch's submit call began; 0 without profiling. */
                    std::uint64_t submit_steady_ns = 0;
                };

                /**
                 * @brief Holds one worker's in-flight events and never drops one.
                 * @see modules/engine/scheduler/README.md
                 */
                struct ActiveEventList
                {
                    /** @brief Inline capacity before any heap allocation is needed. */
                    static constexpr size_t K_INLINE_CAP = 256;

                    PolledEvent inline_events[K_INLINE_CAP];   /**< Inline fast-path storage. */
                    size_t inline_count = 0;                 /**< Entries held inline (≤ K_INLINE_CAP). */
                    std::vector<PolledEvent> spill;          /**< Overflow storage, used only past K_INLINE_CAP. */

                    // Backoff and stall state belong to the one worker that owns this list.
                    /** @brief Counter for adaptive backoff strategy. */
                    size_t backoff_counter = 0;
                    /** @brief Consecutive no-progress polls, used to drive lazy events. */
                    size_t stall_polls_ = 0;

                    /** @brief Total number of tracked events, inline plus spilled. */
                    size_t size() const { return inline_count + spill.size(); }

                    bool is_empty() const { return inline_count == 0 && spill.empty(); }

                    /**
                     * @brief Indexes the list as one contiguous sequence.
                     *
                     * Indices [0, inline_count) address the inline buffer; the rest
                     * address the spill vector in order.
                     * @param i Logical index in [0, size()).
                     * @return Reference to the addressed entry.
                     */
                    PolledEvent& operator[](size_t i)
                    {
                        return i < inline_count ? inline_events[i]
                                                : spill[i - inline_count];
                    }

                    /**
                     * @brief Records an in-flight event. Never fails.
                     *
                     * Fills the inline buffer first, then spills to the heap. It has no
                     * full or overflow path and never drops an event.
                     * @param pe The event/task pair to track.
                     */
                    void push(const PolledEvent& pe)
                    {
                        if (inline_count < K_INLINE_CAP)
                            inline_events[inline_count++] = pe;
                        else
                            spill.push_back(pe);
                    }

                    /**
                     * @brief Removes entry @p index in O(1) by moving the tail into it.
                     *
                     * The tail is the last spill entry when the spill vector is not empty,
                     * and the last inline entry otherwise.
                     * @param index Logical index to remove; out-of-range is a no-op.
                     */
                    void remove_at(size_t index)
                    {
                        const size_t n = size();
                        if (index >= n) return;

                        const size_t last = n - 1;
                        if (index != last)
                            (*this)[index] = std::move((*this)[last]);

                        if (!spill.empty())
                            spill.pop_back();
                        else
                            --inline_count;
                    }
                };

                /**
                 * @brief Names the coordinator told of every executed graph node this poller reaps.
                 * @pre No worker is polling.
                 * @param offload Not owned; null for none.
                 */
                void set_offload_coordinator(Internal::Graph::OffloadCoordinator* offload) noexcept;

                /**
                 * @brief Turns per-node kernel timing capture on or off.
                 * @see modules/engine/scheduler/README.md
                 */
                void set_profiling(bool on) noexcept;

                /**
                 * @brief Wires the plan's event ledger for the round about to run.
                 * @param ledger The plan's ledger, or null when it does not profile.
                 */
                void set_ledger(Internal::Observability::ProfilingLedger* ledger) noexcept;

                /**
                 * @brief Wires the ledger that takes the record of each part a profiled split node submitted.
                 * @param parts Owned by the scheduler and outlives the poller; null records no part.
                 */
                void set_part_ledger(PartLedger* parts) noexcept;

                /**
                 * @brief Wires the scheduler's run-quiescence latch into the poller.
                 * @param latch Owned by the scheduler and outlives the poller; null unwires it.
                 * @see modules/engine/scheduler/README.md
                 */
                void set_inflight_tracker(QuiescenceLatch* latch) noexcept;

                /**
                 * @brief Names the port every poll asks whether an event is complete through.
                 * @pre No worker is polling.
                 * @param readiness Not owned; null restores the SYCL runtime.
                 */
                void set_event_readiness(EventReadiness* readiness) noexcept
                {
                    readiness_ = readiness != nullptr ? readiness : &sycl_readiness_;
                }

            private:
                /**
                 * @brief Turns an entry whose query or wait threw into what a skipped task is:
                 *        ready, eventless and not executed.
                 * @return True, the value the entry's done flag takes.
                 */
                static bool reap_failed(PolledEvent& entry);

                /**
                 * @brief Records one newly-ready task that will later be reaped here.
                 *
                 * Paired one-to-one with drop_inflight(): every task that reaches
                 * poll_events' release did so via submit() or a successor push, and is
                 * counted exactly once.
                 */
                void add_inflight() noexcept
                {
                    if (quiescence_ != nullptr)
                        quiescence_->add();
                }

                /**
                 * @brief Accounts for one task leaving the run and wakes the waiter on the last
                 *        one.
                 * @see modules/engine/scheduler/README.md
                 */
                void drop_inflight() noexcept
                {
                    if (quiescence_ != nullptr)
                        quiescence_->retire();
                }

                /** @brief Run-quiescence latch, owned by the scheduler; null when none is wired. */
                QuiescenceLatch* quiescence_ = nullptr;

                /** @brief Told of each locally completed graph node; null for none. */
                Internal::Graph::OffloadCoordinator* offload_ = nullptr;
                /** @brief Whether to accumulate per-node kernel timing on completion. */
                std::atomic<bool> profiling_{false};
                /** @brief The armed round's event ledger, or null when it does not profile. */
                std::atomic<Internal::Observability::ProfilingLedger*> ledger_{nullptr};
                /** @brief Takes the record of each part a profiled split node submitted; null records none. */
                PartLedger* part_ledger_ = nullptr;
                /** @brief Lets one poller at a time take a node's submitted parts. */
                std::mutex parts_mutex_;
                /** @brief The SYCL runtime, the port a poller asks by default. */
                SYCLEventReadiness sycl_readiness_;
                /** @brief The port every poll asks; never null. */
                EventReadiness* readiness_ = &sycl_readiness_;
                /** @brief Counts polls that waited on their oldest event, across workers. */
                std::atomic<std::uint64_t> stall_drives_{0};
                /** @brief Maximum value for the backoff counter. */
                static constexpr size_t K_MAX_BACKOFF = 64;
                /** @brief No-progress polls before forcing a blocking wait. */
                static constexpr size_t K_STALL_DRIVE_THRESHOLD = 32;

            public:
                /**
                 * @brief Keeps @p first when it holds a failure and logs @p next as the one dropped;
                 *        otherwise stores @p next in it.
                 */
                static void keep_first_failure(std::optional<Error>& first, Error next);

                /** @brief Returns how many stalled polls waited on their oldest event since the last take. */
                [[nodiscard]] std::uint64_t stall_drives() const noexcept;

                /** @brief Returns the stalled-poll count and starts it again from zero. */
                std::uint64_t take_stall_drives() noexcept;

                /**
                 * @brief Checks for completed events and triggers successors.
                 *
                 * Reaps an entry whose status query or wait throws as a task that did not
                 * execute, and returns the first such failure once the pass is over.
                 * @return The error of the first query or wait that threw, or nothing when none did.
                 */
                template<typename QueueType>
                [[nodiscard]] std::optional<Error> poll_events(ActiveEventList& active_events,
                                                               QueueType& local_queue)
                {
                    if (active_events.is_empty())
                        return std::nullopt;

                    // Backoff and stall state are read from the caller's own ActiveEventList.
                    size_t& backoff_counter = active_events.backoff_counter;
                    size_t& stall_polls_ = active_events.stall_polls_;

                    // skip checks if backoff is active to reduce overhead
                    if (backoff_counter > 0)
                    {
                        if (backoff_counter > 16)
                            std::this_thread::yield();

                        backoff_counter--;
                        return std::nullopt;
                    }

                    const bool profiling = profiling_.load(std::memory_order_acquire);

                    bool progress = false;
                    std::optional<Error> first_failure;
                    for (size_t i = 0; i < active_events.size(); )
                    {
                        PolledEvent& entry = active_events[i];
                        bool done = entry.ready;
                        EventReadiness& readiness = *readiness_;
                        Result<void> polled = SYCL::translate_exceptions([&entry, &done, &readiness]()
                        {
                            if (!done)
                                done = readiness.is_complete(entry.event);

                            // wait() on a complete event makes the runtime flush USM visibility.
                            if (done && entry.has_event)
                                readiness.wait(entry.event);
                        });
                        if (!polled)
                        {
                            keep_first_failure(first_failure, std::move(polled.error()));
                            done = reap_failed(entry);
                        }

                        if (done)
                        {
                            // Every node completes here, so profiling adds once per dispatch.
                            if (profiling)
                                accumulate_profiling(entry);

                            // A split node completes with its last share; a part on a worker may end later.
                            const bool completes = ends_last_share(entry.task);

                            // Told before successors are released, and only of a task that ran.
                            if (completes && offload_ != nullptr && entry.executed)
                                report_local_completion(entry.task);

                            if (completes)
                                trigger_successors(entry.task, local_queue);

                            if (entry.task)
                                entry.task->release();

                            // Dropped after successors are counted; the count never dips to zero.
                            drop_inflight();

                            // remove_at() moves the last entry into slot i, so i does not advance.
                            active_events.remove_at(i);
                            progress = true;
                        }
                        else
                            ++i;
                    }

                    // adjust backoff based on progress
                    if (progress)
                    {
                        backoff_counter = 0;
                        stall_polls_ = 0;
                    }
                    else
                    {
                        backoff_counter = std::min(backoff_counter + 2, K_MAX_BACKOFF);

                        // After K_STALL_DRIVE_THRESHOLD idle polls the oldest event is waited on.
                        if (++stall_polls_ >= K_STALL_DRIVE_THRESHOLD && !active_events.is_empty())
                        {
                            stall_drives_.fetch_add(1, std::memory_order_relaxed);
                            auto& oldest = active_events[0];
                            if (oldest.has_event)
                            {
                                EventReadiness& readiness = *readiness_;
                                Result<void> waited = SYCL::translate_exceptions(
                                    [&oldest, &readiness]() { readiness.wait(oldest.event); });
                                if (!waited)
                                {
                                    keep_first_failure(first_failure, std::move(waited.error()));
                                    reap_failed(oldest);
                                }
                            }
                            oldest.ready = true;
                            stall_polls_ = 0;
                            backoff_counter = 0;
                        }
                    }

                    // Every failed entry was reaped above, so no later poll meets it again.
                    return first_failure;
                }

            private:
                /**
                 * @brief Ends the polled share of a split node and returns whether it was the node's last; true for
                 *        any other task.
                 * @see modules/engine/scheduler/README.md
                 */
                [[nodiscard]] static bool ends_last_share(SushiRuntime::Internal::Scheduler::Task* task) noexcept;

                /**
                 * @brief Tells the installed coordinator that the pool finished a graph node.
                 * @pre offload_ is not null.
                 * @param task The reaped task; null or a non-graph task is not reported.
                 */
                void report_local_completion(SushiRuntime::Internal::Scheduler::Task* task) noexcept;

                /**
                 * @brief Writes this dispatch's event record before the completion is published.
                 *
                 * A dispatch that leaves no record is counted in the ledger under its cause.
                 * @see modules/engine/scheduler/README.md
                 */
                void accumulate_profiling(const PolledEvent& pe) noexcept;

                /**
                 * @brief Hands the part ledger one record per part @p node submitted, narrows each part's device
                 *        pairing by its window, and forgets the parts; two pollers of one node take them once.
                 * @param reap_steady_ns Steady reading taken after the node's completion was seen.
                 */
                void record_parts(Internal::Graph::Node& node, Internal::Observability::ProfilingLedger& ledger,
                                  std::uint64_t reap_steady_ns) noexcept;

                /**
                 * @brief Makes runnable every successor a finished task freed.
                 * @param queue Current thread's task queue to push new ready nodes.
                 * @see modules/engine/scheduler/README.md
                 */
                template<typename QueueType>
                void trigger_successors(SushiRuntime::Internal::Scheduler::Task* task, QueueType& queue)
                {
                    if (!task)
                    {
                        return;
                    }

                    static thread_local SushiRuntime::Internal::Scheduler::ReadySink freed;
                    freed.clear();
                    task->on_complete(freed);

                    for (SushiRuntime::Internal::Scheduler::Task* succ : freed)
                    {
                        succ->add_ref();
                        add_inflight();
                        queue.push(succ);
                    }
                }
        };
        
    } // namespace Scheduler
} // namespace SushiRuntime
