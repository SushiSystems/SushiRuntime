/**************************************************************************/
/* scheduled_batch_run.cpp                                                */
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
 * @file scheduled_batch_run.cpp
 * @brief Implements ScheduledBatchRun over the engine's sequence of plans.
 * @author Mustafa Garip
 * @see modules/surface/api/source/step_layers.md
 */

#include "scheduled_batch_run.hpp"

#include <vector>

#include <SushiRuntime/core/cancel_signal.hpp>
#include <SushiRuntime/engine_handles/plan_access.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>

#include "batch_steps.hpp"

namespace SushiRuntime
{
    namespace Detail
    {
        ScheduledBatchRun::ScheduledBatchRun(Internal::Execution::ExecutionEngine& engine) noexcept
            : engine_(engine)
        {
        }

        Result<void> ScheduledBatchRun::start(std::vector<BatchStep>& batch)
        {
            std::vector<Internal::Execution::SequenceEntry> sequence;
            sequence.reserve(batch.size());
            for (BatchStep& entry : batch)
                sequence.push_back(Internal::Execution::SequenceEntry{
                    *engine_plan(entry.target.plan), entry.steps,
                    Internal::Execution::StepPrelude{&entry, &prepare_batch_step}});
            return engine_.submit_sequence(sequence);
        }

        bool ScheduledBatchRun::has_ended()
        {
            return engine_.run_finished();
        }

        Result<void> ScheduledBatchRun::finish()
        {
            return engine_.complete();
        }

        bool ScheduledBatchRun::was_cut_short() const noexcept
        {
            // A cancel makes the pool skip the rest of the step it meets.
            return engine_.cancel_signal().is_cancelled();
        }
    } // namespace Detail
} // namespace SushiRuntime
