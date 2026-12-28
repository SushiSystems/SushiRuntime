/**************************************************************************/
/* batch_run_handle.hpp                                                   */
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
 * @file batch_run_handle.hpp
 * @brief Declares BatchRunHandle, the handle to a batch of graphs started as one pending run.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
 */

#pragma once

#include <atomic>
#include <utility>
#include <vector>

#include <SushiRuntime/api/detail/dropped_outcome.hpp>
#include <SushiRuntime/api/detail/step_run.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/error_translation.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/report/run_report.hpp>

namespace SushiRuntime
{
    class RunBatch;

    /**
     * @brief Owns a batch that was started but not yet waited for, and finishes it on destruction.
     * @pre No graph of a pending batch is moved or destroyed.
     * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
     */
    class [[nodiscard]] BatchRunHandle
    {
        public:
            /** @brief Constructs a handle that owns no batch. */
            BatchRunHandle() = default;

            /** @brief Takes over other's batch, leaving it owning none. */
            BatchRunHandle(BatchRunHandle&& other) noexcept
                : batch_(std::move(other.batch_)), state_(std::move(other.state_)),
                  pending_(other.pending_), waitable_(other.waitable_)
            {
                other.pending_ = false;
                other.waitable_ = false;
            }

            /** @brief Settles this handle's own batch, then takes over other's. */
            BatchRunHandle& operator=(BatchRunHandle&& other) noexcept
            {
                if (this != &other)
                {
                    settle();
                    batch_ = std::move(other.batch_);
                    state_ = std::move(other.state_);
                    pending_ = other.pending_;
                    waitable_ = other.waitable_;
                    other.pending_ = false;
                    other.waitable_ = false;
                }
                return *this;
            }

            BatchRunHandle(const BatchRunHandle&) = delete;
            BatchRunHandle& operator=(const BatchRunHandle&) = delete;

            /** @brief Waits for an unwaited batch, discarding its outcome. */
            ~BatchRunHandle() { settle(); }

            /** @brief Returns whether this handle owns a started batch that must be waited for. */
            [[nodiscard]] bool pending() const noexcept { return pending_; }

            /**
             * @brief Returns whether waiting would return at once.
             * @return True when the batch is done, or the handle owns no started batch.
             */
            [[nodiscard]] bool ready() const
            {
                return !pending_ || Detail::batch_finished(state_);
            }

            /**
             * @brief Blocks until every step of the batch finishes, advances every State and
             *        returns one report for the whole batch.
             * @return The report, or the Error that ended the batch; an empty batch returns a
             *         successful report of no task.
             */
            [[nodiscard]] Result<RunReport, Error> wait() noexcept
            {
                RunReport report;
                auto waited = wait(report);
                if (!waited)
                    return make_error(std::move(waited.error()));
                return std::move(report);
            }

            /**
             * @brief Blocks until the batch finishes and reports into reuse.
             * @param reuse The report to overwrite; its previous contents are lost.
             * @return A pointer to reuse, or the Error that ended the batch.
             */
            [[nodiscard]] Result<RunReport*, Error> wait(RunReport& reuse) noexcept
            {
                reuse.reset();
                reuse.is_successful = false;
                if (!waitable_)
                    return make_error(Detail::error_without_throwing(
                        ErrorCode::InvalidState,
                        "BatchRunHandle::wait(): this handle owns no batch, because it was "
                        "already waited for or moved from; start one with RunBatch::run_async()."));
                waitable_ = false;
                if (!pending_)
                {
                    reuse.is_successful = true;
                    return &reuse;
                }
                pending_ = false;
                Result<void> finished;
                const InFlightRelease release{this};
                const Result<void> thrown = Detail::translate_exceptions(
                    ErrorCode::KernelFailed, [this, &finished, &reuse]()
                {
                    finished = Detail::finish_batch(batch_, state_, reuse);
                });
                if (!thrown)
                    return make_error(thrown.error());
                if (!finished)
                    return make_error(finished.error());
                return &reuse;
            }

        private:
            friend class RunBatch;

            /**
             * @brief Takes the entries of a batch and marks the handle waitable.
             * @param batch The entries; empty for a batch of no graph.
             */
            explicit BatchRunHandle(std::vector<Detail::BatchStep> batch) noexcept
                : batch_(std::move(batch)), waitable_(true)
            {
            }

            /** @brief Takes one run off each entry's graph count when the wait ends. */
            struct InFlightRelease
            {
                BatchRunHandle* handle; /**< The handle whose batch ended. */

                /** @brief Lowers the counts. */
                ~InFlightRelease() { handle->count_in_flight(false); }
            };

            /** @brief Raises or lowers, by one per entry, the count each entry's graph cancel() reads. */
            void count_in_flight(bool raise) noexcept
            {
                for (const Detail::BatchStep& entry : batch_)
                {
                    if (raise)
                        entry.in_flight->fetch_add(1, std::memory_order_acq_rel);
                    else
                        entry.in_flight->fetch_sub(1, std::memory_order_acq_rel);
                }
            }

            /** @brief Finishes a batch nobody waited for and drops its outcome. */
            void settle() noexcept
            {
                if (!pending_)
                    return;
                RunReport dropped;
                const Result<RunReport*, Error> outcome = wait(dropped);
                if (!outcome)
                    Detail::log_dropped_outcome(outcome.error(), "the destruction of a BatchRunHandle");
            }

            /** @brief The entries of the batch; their addresses stay put while it is pending. */
            std::vector<Detail::BatchStep> batch_;

            /** @brief The pending run and what submit_batch() recorded when it started it. */
            Detail::BatchRunState state_{};

            /** @brief Whether the batch was started and has not been waited for. */
            bool pending_ = false;

            /** @brief Whether wait() still has an outcome to give. */
            bool waitable_ = false;
    };
} // namespace SushiRuntime
