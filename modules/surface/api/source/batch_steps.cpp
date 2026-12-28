/**************************************************************************/
/* batch_steps.cpp                                                        */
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
 * @file batch_steps.cpp
 * @brief Implements the step prelude of a batch entry and the reset of an entry's counts.
 * @see modules/surface/api/source/step_layers.md
 * @author Mustafa Garip
 */

#include "batch_steps.hpp"

#include <SushiRuntime/api/detail/late_count_resolution.hpp>
#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/error_translation.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/task/run_work_scope.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        namespace
        {
            /** @brief Returns every count of an entry to its own source. */
            void clear_counts(const BatchStep& entry) noexcept
            {
                for (const LateCountValue& count : entry.counts)
                    clear_entry_count(count.count);
            }
        } // namespace

        void prepare_batch_step(void* owner, std::size_t step)
        {
            // Hooks and providers are work of the run, whose host accesses it orders itself.
            const Internal::Graph::RunWorkScope running;
            BatchStep& entry = *static_cast<BatchStep*>(owner);
            const StepTarget& target = entry.target;
            // The plan is rearmed first, so a step whose hooks threw still ends.
            target.rearm(target.owner);
            if (step == 0)
                entry.first_ns = run_clock(*target.context).now_ns();
            entry.started = step + 1;
            const Result<void> prepared =
                translate_exceptions(ErrorCode::KernelFailed, [&entry, step]()
            {
                const StepTarget& named = entry.target;
                if (step != 0 || entry.follows_itself)
                    named.steps->after_step();
                if (step == 0 && entry.previous != nullptr)
                    clear_counts(*entry.previous);
                for (const LateCountValue& count : entry.counts)
                    write_entry_count(count.count, count.value);
                named.hooks->run(step);
                named.steps->before_step();
            });
            if (prepared)
                return;
            if (!entry.failure)
                entry.failure = prepared.error();
            cancel_run(*target.context);
        }

        void clear_batch_counts(const std::vector<BatchStep>& batch) noexcept
        {
            for (const BatchStep& entry : batch)
                clear_counts(entry);
        }
    } // namespace Detail
} // namespace SushiRuntime
