/**************************************************************************/
/* in_order_batch_run.cpp                                                 */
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
 * @file in_order_batch_run.cpp
 * @brief Implements InOrderBatchRun over the submitters of its entries' chains and replays.
 * @author Mustafa Garip
 * @see modules/surface/api/source/step_layers.md
 */

#include "in_order_batch_run.hpp"

#include <cstddef>
#include <memory>
#include <utility>
#include <vector>

#include <SushiRuntime/api/api_log_category.hpp>
#include <SushiRuntime/core/cancel_signal.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/device/queue_flavour.hpp>
#include <SushiRuntime/engine_handles/plan_access.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/report/run_report.hpp>
#include <SushiRuntime/sycl/error_translation.hpp>
#include <SushiRuntime/sycl/event_wait.hpp>
#include <SushiRuntime/sycl/queue_marker.hpp>

#include "batch_steps.hpp"
#include "layer_submitters.hpp"

namespace SushiRuntime
{
    namespace Detail
    {
        namespace
        {
            /** @brief Returns the run of @p entry's plan on the layer the entry names. */
            std::unique_ptr<StepSubmitter>
            submitter_of(Internal::Execution::RuntimeContext& context, const BatchStep& entry)
            {
                const auto make = [&context, &entry](auto kind) -> std::unique_ptr<StepSubmitter>
                {
                    return std::make_unique<typename decltype(kind)::Type>(
                        context, *engine_plan(entry.target.plan), entry.steps);
                };
                return with_submitter_kind(entry.layer, make);
            }
        } // namespace

        InOrderBatchRun::InOrderBatchRun(Internal::Execution::RuntimeContext& context) noexcept
            : context_(context)
        {
        }

        Result<void> InOrderBatchRun::start(std::vector<BatchStep>& batch)
        {
            // A plan listed twice is recorded for both entries before a step of either runs.
            runs_.reserve(batch.size());
            for (const BatchStep& entry : batch)
                runs_.push_back(submitter_of(context_, entry));
            for (std::size_t i = 0; i < batch.size() && !failure_; ++i)
                submit_entry(*runs_[i], batch[i]);
            const std::size_t device = engine_plan(batch.front().target.plan)->chain.queue_index;
            mark_end(context_.devices().queue(device, Internal::Device::QueueFlavour{true, false}));
            return {};
        }

        bool InOrderBatchRun::has_ended()
        {
            return !end_ || !Internal::SYCL::is_pending(*end_);
        }

        Result<void> InOrderBatchRun::finish()
        {
            for (const std::unique_ptr<StepSubmitter>& run : runs_)
            {
                Result<void> finished = run->finish();
                if (!finished && !failure_)
                    failure_ = std::move(finished.error());
            }
            runs_.clear();
            if (failure_)
                return make_error(std::move(*failure_));
            return {};
        }

        bool InOrderBatchRun::was_cut_short() const noexcept
        {
            return is_cut_short_;
        }

        void InOrderBatchRun::submit_entry(StepSubmitter& run, BatchStep& entry)
        {
            const CancelSignal& cancel = context_.execution_engine().cancel_signal();
            std::size_t submitted = 0;
            while (submitted < entry.steps && !cancel.is_cancelled())
            {
                const StepLaunch launch = next_launch(run, submitted, entry.steps - submitted);
                for (std::size_t step = 0; step < launch.steps; ++step)
                    prepare_batch_step(&entry, launch.first + step);
                // The entry keeps what a provider threw, and the batch is cancelled.
                if (entry.failure)
                    return;
                Result<void> launched = run.submit(launch);
                if (!launched)
                {
                    failure_ = std::move(launched.error());
                    return;
                }
                submitted += launch.steps;
            }
            is_cut_short_ = is_cut_short_ || submitted < entry.steps;
        }

        void InOrderBatchRun::mark_end(sycl::queue& queue)
        {
            const Result<void> marked = Internal::SYCL::translate_exceptions(
                [this, &queue]()
                {
                    end_ = Internal::SYCL::submit_queue_marker(queue);
                });
            if (marked)
                return;
            if (!failure_)
                failure_ = marked.error();
            // finish() waits again and takes the errors the queue still holds.
            const Result<void> drained = Internal::SYCL::translate_exceptions(
                [&queue]()
                {
                    queue.wait();
                });
            if (!drained)
                SR_LOG_WARN(K_API_LOG_CATEGORY,
                            "Waiting for a batch whose end could not be marked failed: {}",
                            drained.error().message);
        }
    } // namespace Detail
} // namespace SushiRuntime
