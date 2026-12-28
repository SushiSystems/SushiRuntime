/**************************************************************************/
/* run_batch.hpp                                                          */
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
 * @file run_batch.hpp
 * @brief Declares RunBatch, which starts several graphs as one pending run with one wait.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <SushiRuntime/api/detail/step_run.hpp>
#include <SushiRuntime/api/graph/batch_run_handle.hpp>
#include <SushiRuntime/api/graph/plumbing/step_driver.hpp>
#include <SushiRuntime/api/vocabulary/late_count.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/error_translation.hpp>
#include <SushiRuntime/core/result.hpp>

namespace SushiRuntime
{
    /**
     * @brief Lists graphs and their step counts, then starts them in list order as one pending
     *        run of the runtime.
     * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
     */
    class RunBatch
    {
        public:
            /**
             * @brief Appends a graph that runs the given number of steps after the entries before it.
             * @tparam Owner Graph or DynamicGraph.
             * @param graph Outlives the batch's handle and is not moved while it is pending; one
             *        graph may appear in several entries.
             * @param counts Host counts and the live value each takes for this entry's steps.
             * @return The batch, so that calls chain.
             */
            template <class Owner>
            RunBatch& add(Owner& graph, std::size_t steps = 1, std::vector<LateCountValue> counts = {})
            {
                Entry entry;
                entry.graph = &graph;
                entry.steps = steps;
                entry.counts = std::move(counts);
                entry.refuse = &Detail::StepDriver<Owner>::batch_refusal;
                entry.build = &Detail::StepDriver<Owner>::batch_build;
                entry.target = &Detail::StepDriver<Owner>::batch_target;
                entry.in_flight = &Detail::StepDriver<Owner>::batch_in_flight;
                entries_.push_back(std::move(entry));
                return *this;
            }

            /**
             * @brief Starts every entry's steps in list order without waiting for the last one; a
             *        batch of chains returns once they are submitted, any other batch at once.
             * @return The handle, or the Error that kept the batch from starting: InvalidArgument
             *         for an entry of no step, InvalidState while another run is in flight on the
             *         runtime, a pending batch included, or a graph's own refusal. An empty batch
             *         starts nothing and returns a handle whose wait() succeeds.
             */
            [[nodiscard]] Result<BatchRunHandle, Error> run_async() noexcept
            {
                for (const Entry& entry : entries_)
                {
                    if (entry.steps == 0)
                        return make_error(Detail::error_without_throwing(ErrorCode::InvalidArgument,
                            "RunBatch::add(): an entry runs no step; give every entry at least one."));
                    if (std::optional<Error> refusal = entry.refuse(entry.graph))
                        return make_error(std::move(*refusal));
                }
                for (const Entry& entry : entries_)
                {
                    Result<void> built = entry.build(entry.graph);
                    if (!built)
                        return make_error(std::move(built.error()));
                }
                std::vector<Detail::BatchStep> batch;
                const Result<void> listed = Detail::translate_exceptions(
                    ErrorCode::KernelFailed, [this, &batch]()
                {
                    batch.reserve(entries_.size());
                    for (const Entry& entry : entries_)
                    {
                        Detail::BatchStep step;
                        step.target = entry.target(entry.graph);
                        step.steps = entry.steps;
                        step.counts = entry.counts;
                        step.in_flight = entry.in_flight(entry.graph);
                        batch.push_back(std::move(step));
                    }
                });
                if (!listed)
                    return make_error(listed.error());

                BatchRunHandle handle(std::move(batch));
                if (handle.batch_.empty())
                    return std::move(handle);
                // The batch counts as in flight on each graph before its cancellation is reset.
                handle.count_in_flight(true);
                Result<void> submitted;
                const Result<void> thrown = Detail::translate_exceptions(
                    ErrorCode::KernelFailed, [&handle, &submitted]()
                {
                    submitted = Detail::submit_batch(handle.batch_, handle.state_);
                });
                if (!thrown || !submitted)
                {
                    handle.count_in_flight(false);
                    return make_error(!thrown ? thrown.error() : submitted.error());
                }
                handle.pending_ = true;
                return std::move(handle);
            }

        private:
            /** @brief Names one graph of the batch without naming its type. */
            struct Entry
            {
                void* graph = nullptr;                               /**< The Owner. */
                std::size_t steps = 1;                               /**< Steps it runs. */
                std::vector<LateCountValue> counts;                  /**< Its entry's count values. */
                std::optional<Error> (*refuse)(void*) noexcept = nullptr; /**< Its run entry check. */
                Result<void> (*build)(void*) noexcept = nullptr;     /**< Builds its plan. */
                Detail::StepTarget (*target)(void*) noexcept = nullptr; /**< Names its plan and hooks. */
                std::atomic<std::uint32_t>* (*in_flight)(void*) noexcept = nullptr; /**< Its cancel() count. */
            };

            /** @brief The graphs in the order they run. */
            std::vector<Entry> entries_;
    };
} // namespace SushiRuntime
