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
 * @brief Implements the step loops: the scheduler's, the in-order one and the replay's launches.
 * @see modules/surface/api/source/step_layers.md
 * @author Mustafa Garip
 */

#include "layer_steps.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

#include <SushiRuntime/core/cancel_signal.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/execution/chain_replay.hpp>
#include <SushiRuntime/execution/chain_run.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/execution/host_step_run.hpp>
#include <SushiRuntime/execution/launch_budget.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/execution/runtime_settings.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>

#include <SushiRuntime/engine_handles/plan_access.hpp>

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

            /** @brief Submits one step of a chained run, stamping its index into event records. */
            Result<void> submit_one(Internal::Execution::ChainRun& run, std::size_t step,
                                    std::size_t)
            {
                return run.submit_step(static_cast<std::uint32_t>(step));
            }

            /**
             * @brief Submits one step of a replayed run; every step replays the same recording.
             * @param before_drain Steps the run submits before it next waits, this one included.
             */
            Result<void> submit_one(Internal::Execution::ChainReplay& run, std::size_t,
                                    std::size_t before_drain)
            {
                return run.submit(1, before_drain);
            }

            /** @brief Runs one step of a hosted run here, stamping its index into dispatch records. */
            Result<void> submit_one(Internal::Execution::HostStepRun& run, std::size_t step,
                                    std::size_t)
            {
                return run.submit_step(static_cast<std::uint32_t>(step));
            }

            /** @brief Returns the recording a replayed run replayed. */
            ReplayStatistics replayed_by(const Internal::Execution::ChainReplay& run)
            {
                return run.statistics();
            }

            /** @brief Returns the defaults, since @p run replays no recording. */
            template <class InOrderRun>
            ReplayStatistics replayed_by(const InOrderRun&) noexcept
            {
                return {};
            }

            /**
             * @brief Runs the steps from this thread on one in-order queue, as a chain or a replay.
             * @tparam InOrderRun ChainRun, ChainReplay or HostStepRun, bound to the target's plan.
             * @param fixed_steps The run's step count when @p sync is StepSync::AtEnd.
             * @return The steps run and what they replayed, or the fault a step recorded.
             * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
             */
            template <class InOrderRun>
            Result<SteppedRun> run_in_order(InOrderRun& run, const StepTarget& target,
                                            StepPredicate keep_going, const CancelSignal& cancel,
                                            StepSync sync, std::size_t fixed_steps)
            {
                const StepMachinery& steps = *target.steps;
                const bool wait_every_step = (sync == StepSync::EveryStep);
                const bool advance_unchecked = !wait_every_step;
                std::size_t executed = 0;
                while (keep_going(executed) && !cancel.is_cancelled())
                {
                    // The step queued before this one has not advanced the States yet.
                    ready_step(target, executed, advance_unchecked && executed != 0);
                    const bool counts_down = advance_unchecked && fixed_steps > executed;
                    Result<void> submitted =
                        submit_one(run, executed, counts_down ? fixed_steps - executed : 1);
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
                    ++executed;
                }
                Result<void> finished = run.finish();
                if (!finished)
                    return make_error(std::move(finished.error()));
                if (std::optional<Error> fault = steps.take_fault())
                    return make_error(std::move(*fault));

                // With one wait at the end the last step advances the States once checked.
                if (advance_unchecked && executed != 0)
                    steps.after_step();
                return SteppedRun{executed, replayed_by(run)};
            }

            /**
             * @brief Runs @p total replayed steps @p per_launch a launch, and the steps short of
             *        a whole launch one at a time, waiting once at the end.
             * @param per_launch The steps of the plan's launch recording, two or more.
             * @pre The target has no hooks; the run's nodes read no host state a step changes.
             * @return The steps run and what they replayed, or the fault a step recorded.
             * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
             */
            Result<SteppedRun> run_launches(Internal::Execution::ChainReplay& replay,
                                            const StepTarget& target, std::size_t total,
                                            const CancelSignal& cancel, std::size_t per_launch)
            {
                const StepMachinery& steps = *target.steps;
                std::size_t executed = 0;
                while (executed < total && !cancel.is_cancelled())
                {
                    const std::size_t launched = total - executed >= per_launch ? per_launch : 1;
                    // Each step of the launch readies the host as a step of its own would.
                    for (std::size_t step = executed; step < executed + launched; ++step)
                        ready_step(target, step, step != 0);
                    Result<void> submitted = replay.submit(launched, (total - executed) / launched);
                    if (!submitted)
                        return make_error(std::move(submitted.error()));
                    executed += launched;
                }
                Result<void> finished = replay.finish();
                if (!finished)
                    return make_error(std::move(finished.error()));
                if (std::optional<Error> fault = steps.take_fault())
                    return make_error(std::move(*fault));

                // The last step advances the States once its launch is checked.
                if (executed != 0)
                    steps.after_step();
                return SteppedRun{executed, replay.statistics()};
            }

            /**
             * @brief Runs the steps as replays of the plan's recordings from this thread; a fixed
             *        count of at least one launch runs several steps a launch.
             * @param fixed_steps The run's step count when @p sync is StepSync::AtEnd.
             * @pre prepare_replay() returned true for the target's plan.
             * @return The steps run and what they replayed, or the fault a step recorded.
             * @see docs/design/GRAPH_REPLAY/README.md
             */
            Result<SteppedRun> run_replayed(const StepTarget& target, StepPredicate keep_going,
                                            RuntimeContext& context, const CancelSignal& cancel,
                                            StepSync sync, std::size_t fixed_steps)
            {
                CompiledGraph& plan = *engine_plan(target.plan);
                const std::size_t node_budget = context.settings().replay_launch_nodes;
                const std::size_t per_launch =
                    sync == StepSync::AtEnd
                        ? Internal::Execution::launch_steps(plan.chain, node_budget)
                        : 1;
                const bool launches = per_launch > 1 && fixed_steps >= per_launch &&
                                      Internal::Execution::prepare_launch_steps(context, plan);
                Internal::Execution::ChainReplay replay(context, plan);
                if (launches)
                    return run_launches(replay, target, fixed_steps, cancel, per_launch);
                return run_in_order(replay, target, keep_going, cancel, sync, fixed_steps);
            }
        } // namespace

        Result<SteppedRun> run_layer_steps(ExecutionLayer layer, const StepTarget& target,
                                           StepPredicate keep_going, RuntimeContext& context,
                                           ExecutionEngine& engine, StepSync sync,
                                           std::size_t fixed_steps)
        {
            const CancelSignal& cancel = engine.cancel_signal();
            switch (layer)
            {
                case ExecutionLayer::Host:
                {
                    Internal::Execution::HostStepRun hosted(context, *engine_plan(target.plan));
                    return run_in_order(hosted, target, keep_going, cancel, sync, fixed_steps);
                }
                case ExecutionLayer::Replay:
                    return run_replayed(target, keep_going, context, cancel, sync, fixed_steps);
                case ExecutionLayer::Chain:
                {
                    Internal::Execution::ChainRun chain(context, *engine_plan(target.plan));
                    return run_in_order(chain, target, keep_going, cancel, sync, fixed_steps);
                }
                case ExecutionLayer::Scheduler:
                    break;
            }
            return run_scheduled(target, keep_going, engine, cancel);
        }
    } // namespace Detail
} // namespace SushiRuntime
