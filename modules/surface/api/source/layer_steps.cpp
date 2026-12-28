/**************************************************************************/
/* layer_steps.cpp                                                        */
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
 * @file layer_steps.cpp
 * @brief Implements the step loops: the scheduler's and the one every in-order layer shares.
 * @see modules/surface/api/source/step_layers.md
 * @author Mustafa Garip
 */

#include "layer_steps.hpp"

#include <cstddef>
#include <optional>
#include <utility>

#include <SushiRuntime/core/cancel_signal.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/engine_handles/plan_access.hpp>
#include <SushiRuntime/execution/chain_run.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/execution/host_step_run.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>

#include "replay_submitter.hpp"
#include "single_step_submitter.hpp"
#include "step_submitter.hpp"

namespace SushiRuntime
{
    namespace Detail
    {
        namespace
        {
            using Internal::Execution::ExecutionEngine;
            using Internal::Execution::RuntimeContext;
            using Internal::Graph::CompiledGraph;

            /**
             * @brief Runs the steps on the work-stealing scheduler, waiting after each.
             * @param keep_going Called with the count of completed steps before each step.
             * @return The number of steps run, or the fault a step recorded.
             */
            Result<SteppedRun> run_scheduled(const StepTarget& target, StepPredicate keep_going,
                                             ExecutionEngine& engine, const CancelSignal& cancel)
            {
                CompiledGraph& plan = *engine_plan(target.plan);
                const StepMachinery& steps = *target.steps;
                std::size_t executed = 0;
                while (keep_going(executed) && !cancel.is_cancelled())
                {
                    // The caller's hooks run first, so a late-bound control reads what they set.
                    target.hooks->run(executed);
                    steps.before_step();

                    target.rearm(target.owner);
                    Result<void> ran = engine.execute(plan);
                    if (!ran)
                        return make_error(std::move(ran.error()));
                    if (std::optional<Error> fault = steps.take_fault())
                        return make_error(std::move(*fault));

                    // States advance after the step so the written next field becomes current.
                    steps.after_step();
                    ++executed;
                }
                return SteppedRun{executed, {}};
            }

            /**
             * @brief Readies the host for one step of an in-order run: advances the States the
             *        step before wrote when @p advance_previous, then runs the caller's hooks,
             *        binds the late controls and rearms the plan.
             */
            void ready_step(const StepTarget& target, std::size_t step, bool advance_previous)
            {
                if (advance_previous)
                    target.steps->after_step();
                // The caller's hooks run first, so a late-bound control reads what they set.
                target.hooks->run(step);
                target.steps->before_step();
                target.rearm(target.owner);
            }

            /**
             * @brief Runs the steps from this thread through @p run, waiting after each or once at
             *        the end, as @p sync says.
             * @param fixed_steps The run's step count when @p sync is StepSync::AtEnd.
             * @pre A target with hooks is run with StepSync::EveryStep.
             * @return The steps run and what they replayed, or the fault a step recorded.
             * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
             */
            Result<SteppedRun> run_in_order(StepSubmitter& run, const StepTarget& target,
                                            StepPredicate keep_going, const CancelSignal& cancel,
                                            StepSync sync, std::size_t fixed_steps)
            {
                const StepMachinery& steps = *target.steps;
                const bool wait_every_step = (sync == StepSync::EveryStep);
                std::size_t executed = 0;
                while (keep_going(executed) && !cancel.is_cancelled())
                {
                    const StepLaunch launch =
                        next_launch(run, executed, wait_every_step ? 1 : fixed_steps - executed);
                    // Each step of a launch readies the host as a step of its own would.
                    for (std::size_t step = executed; step < executed + launch.steps; ++step)
                        ready_step(target, step, !wait_every_step && step != 0);
                    Result<void> submitted = run.submit(launch);
                    if (!submitted)
                        return make_error(std::move(submitted.error()));
                    if (wait_every_step)
                    {
                        Result<void> waited = run.wait();
                        if (!waited)
                            return make_error(std::move(waited.error()));
                        if (std::optional<Error> fault = steps.take_fault())
                            return make_error(std::move(*fault));
                        steps.after_step();
                    }
                    executed += launch.steps;
                }
                Result<void> finished = run.finish();
                if (!finished)
                    return make_error(std::move(finished.error()));
                if (std::optional<Error> fault = steps.take_fault())
                    return make_error(std::move(*fault));

                // With one wait at the end the last step advances the States once checked.
                if (!wait_every_step && executed != 0)
                    steps.after_step();
                return SteppedRun{executed, run.statistics()};
            }
        } // namespace

        Result<SteppedRun> run_layer_steps(ExecutionLayer layer, const StepTarget& target,
                                           StepPredicate keep_going, RuntimeContext& context,
                                           ExecutionEngine& engine, StepSync sync,
                                           std::size_t fixed_steps)
        {
            const CancelSignal& cancel = engine.cancel_signal();
            CompiledGraph& plan = *engine_plan(target.plan);
            switch (layer)
            {
                case ExecutionLayer::Host:
                {
                    SingleStepSubmitter<Internal::Execution::HostStepRun> hosted(context, plan);
                    return run_in_order(hosted, target, keep_going, cancel, sync, fixed_steps);
                }
                case ExecutionLayer::Replay:
                {
                    ReplaySubmitter replayed(context, plan,
                                             sync == StepSync::AtEnd ? fixed_steps : 1);
                    return run_in_order(replayed, target, keep_going, cancel, sync, fixed_steps);
                }
                case ExecutionLayer::Chain:
                {
                    SingleStepSubmitter<Internal::Execution::ChainRun> chained(context, plan);
                    return run_in_order(chained, target, keep_going, cancel, sync, fixed_steps);
                }
                case ExecutionLayer::Scheduler:
                    break;
            }
            return run_scheduled(target, keep_going, engine, cancel);
        }
    } // namespace Detail
} // namespace SushiRuntime
