/**************************************************************************/
/* step_run.cpp                                                           */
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
 * @file step_run.cpp
 * @brief Implements the step loops and the report of a run over a built plan.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
 */

#include <SushiRuntime/api/detail/step_run.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <SushiRuntime/api/api_log_category.hpp>
#include <SushiRuntime/api/detail/dropped_outcome.hpp>
#include <SushiRuntime/api/detail/late_count_resolution.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/error_translation.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/execution/chain_replay.hpp>
#include <SushiRuntime/execution/chain_run.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/execution/host_step_plan.hpp>
#include <SushiRuntime/execution/host_step_run.hpp>
#include <SushiRuntime/execution/launch_budget.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/execution/runtime_settings.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/observability/transfer_counters.hpp>
#include <SushiRuntime/partition_session/partition_sessions.hpp>
#include <SushiRuntime/placement/run_placement.hpp>
#include <SushiRuntime/placement/run_placement_policy.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/report/run_observer.hpp>
#include <SushiRuntime/report/run_report.hpp>

#include <SushiRuntime/engine_handles/plan_access.hpp>
#include "partition_measure.hpp"
#include "run_description_builder.hpp"
#include "run_report_builder.hpp"

namespace SushiRuntime
{
    namespace Detail
    {
        namespace
        {
            using Internal::Execution::ExecutionEngine;
            using Internal::Execution::ExecutionMetrics;
            using Internal::Execution::RuntimeContext;
            using Internal::Graph::CompiledGraph;

            /** @brief Copies the engine's counters into the form an AsyncRunState keeps. */
            RunCounters counters_of(const ExecutionMetrics& metrics) noexcept
            {
                RunCounters counters;
                counters.local_steals = metrics.local_steals;
                counters.remote_steals = metrics.remote_steals;
                counters.tasks_completed = metrics.tasks_completed;
                counters.tasks_offloaded = metrics.tasks_offloaded;
                counters.tasks_funnelled = metrics.tasks_funnelled;
                return counters;
            }

            /** @brief Restores the engine's counters from the form an AsyncRunState keeps. */
            ExecutionMetrics metrics_of(const RunCounters& counters) noexcept
            {
                ExecutionMetrics metrics;
                metrics.local_steals = counters.local_steals;
                metrics.remote_steals = counters.remote_steals;
                metrics.tasks_completed = counters.tasks_completed;
                metrics.tasks_offloaded = counters.tasks_offloaded;
                metrics.tasks_funnelled = counters.tasks_funnelled;
                return metrics;
            }

            /**
             * @brief Writes the counts only the runtime sees as profiler counters, into the run's period.
             * @param collector The collector the counters record into.
             * @param before The scheduler counters at the start of the run.
             * @param after The scheduler counters at its end.
             */
            void write_run_counters(Internal::Profile::Collector& collector, const ExecutionMetrics& before,
                                    const ExecutionMetrics& after, std::size_t tasks,
                                    std::size_t host_to_device, std::size_t device_to_host)
            {
                const std::size_t steals = (after.local_steals - before.local_steals) +
                                           (after.remote_steals - before.remote_steals);
                SR_COUNTER(collector, "run.tasks", "tasks", Add, static_cast<double>(tasks));
                SR_COUNTER(collector, "run.steals", "tasks", Add, static_cast<double>(steals));
                SR_COUNTER(collector, "transfer.h2d_bytes", "bytes", Add, static_cast<double>(host_to_device));
                SR_COUNTER(collector, "transfer.d2h_bytes", "bytes", Add, static_cast<double>(device_to_host));
            }

            /**
             * @brief Hands what a blocking run captured to every observer added to the runtime.
             * @param layer The path that ran the plan.
             */
            void observe_run(RuntimeContext& context, ExecutionEngine& engine, CompiledGraph& plan,
                             ExecutionLayer layer)
            {
                if (!context.wants_device_timing())
                    return;
                RunObservation& observation = plan.observation;
                observation.layer = layer;
                if (plan.profiling)
                    engine.collect_profiling(plan, observation);
                else
                {
                    observation.events.clear();
                    observation.device_clocks.clear();
                    observation.drops = DropCounts{};
                    observation.table = plan.node_table;
                    observation.graph_id = plan.graph_id;
                }
                observation.graph_id = plan.graph_id;
                context.notify_run(observation);
            }

            /**
             * @brief Clears every fault record, so a run starts with none of the run before.
             * @pre No kernel of the plan is running.
             */
            void discard_faults(const StepMachinery& steps)
            {
                // take_fault() clears the one record it returns, so the loop ends on none.
                while (steps.take_fault())
                {

                }
            }

            /**
             * @brief Runs the steps on the work-stealing scheduler, waiting after each.
             * @param keep_going Called with the count of completed steps before each step.
             * @return The number of steps run, or the fault a step recorded.
             */
            Result<std::size_t> run_scheduled(const StepTarget& target, StepPredicate keep_going,
                                              ExecutionEngine& engine)
            {
                CompiledGraph& plan = *engine_plan(target.plan);
                const StepMachinery& steps = *target.steps;
                std::size_t executed = 0;
                while (keep_going(executed) && !engine.is_cancelled())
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
                return executed;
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
            Result<void> submit_one(Internal::Execution::ChainRun& run, std::size_t step)
            {
                return run.submit_step(static_cast<std::uint32_t>(step));
            }

            /** @brief Submits one step of a replayed run; every step replays the same recording. */
            Result<void> submit_one(Internal::Execution::ChainReplay& run, std::size_t)
            {
                return run.submit_step();
            }

            /** @brief Runs one step of a hosted run on this thread, stamping its index into dispatch records. */
            Result<void> submit_one(Internal::Execution::HostStepRun& run, std::size_t step)
            {
                return run.submit_step(static_cast<std::uint32_t>(step));
            }

            /**
             * @brief Runs the steps from this thread on one in-order queue, as a chain or a replay.
             * @tparam InOrderRun ChainRun, ChainReplay or HostStepRun, bound to the target's plan.
             * @return The number of steps run, or the fault a step recorded.
             * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
             */
            template <class InOrderRun>
            Result<std::size_t> run_in_order(InOrderRun& run, const StepTarget& target,
                                             StepPredicate keep_going, ExecutionEngine& engine,
                                             StepSync sync)
            {
                const StepMachinery& steps = *target.steps;
                const bool wait_every_step = (sync == StepSync::EveryStep);
                const bool advance_unchecked = !wait_every_step;
                std::size_t executed = 0;
                while (keep_going(executed) && !engine.is_cancelled())
                {
                    // The step queued before this one has not advanced the States yet.
                    ready_step(target, executed, advance_unchecked && executed != 0);
                    Result<void> submitted = submit_one(run, executed);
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
                return executed;
            }

            /**
             * @brief Runs the steps as an in-order chain from this thread.
             * @return The number of steps run, or the fault a step recorded.
             * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
             */
            Result<std::size_t> run_chained(const StepTarget& target, StepPredicate keep_going,
                                            RuntimeContext& context, ExecutionEngine& engine,
                                            StepSync sync)
            {
                Internal::Execution::ChainRun chain(context, *engine_plan(target.plan));
                return run_in_order(chain, target, keep_going, engine, sync);
            }

            /**
             * @brief Runs a fixed count of replayed steps @p per_launch a launch, and the steps
             *        short of a whole launch one at a time, waiting once at the end.
             * @param per_launch The steps of the plan's unrolled recording, two or more.
             * @pre The target has no hooks; the run's nodes read no host state a step changes.
             * @return The number of steps run, or the fault a step recorded.
             * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
             */
            Result<std::size_t> run_launches(Internal::Execution::ChainReplay& replay,
                                             const StepTarget& target, StepPredicate keep_going,
                                             ExecutionEngine& engine, std::size_t per_launch)
            {
                const StepMachinery& steps = *target.steps;
                std::size_t executed = 0;
                while (keep_going(executed) && !engine.is_cancelled())
                {
                    const bool whole = keep_going(executed + per_launch - 1);
                    const std::size_t launched = whole ? per_launch : 1;
                    // Each step of the launch readies the host as a step of its own would.
                    for (std::size_t step = executed; step < executed + launched; ++step)
                        ready_step(target, step, step != 0);
                    Result<void> submitted = whole ? replay.submit_launch() : replay.submit_step();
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
                return executed;
            }

            /**
             * @brief Runs the steps as replays of the plan's recordings from this thread; a fixed
             *        count of at least one launch runs several steps a launch.
             * @pre prepare_replay() returned true for the target's plan.
             * @return The number of steps run, or the fault a step recorded.
             * @see docs/design/GRAPH_REPLAY/README.md
             */
            Result<std::size_t> run_replayed(const StepTarget& target, StepPredicate keep_going,
                                             RuntimeContext& context, ExecutionEngine& engine,
                                             StepSync sync)
            {
                CompiledGraph& plan = *engine_plan(target.plan);
                const std::size_t per_launch =
                    sync == StepSync::AtEnd ? Internal::Execution::launch_steps(plan.chain) : 1;
                const bool unrolled = per_launch > 1 && keep_going(per_launch - 1) &&
                                      Internal::Execution::prepare_launch_steps(context, plan);
                Internal::Execution::ChainReplay replay(context, plan);
                if (unrolled)
                    return run_launches(replay, target, keep_going, engine, per_launch);
                return run_in_order(replay, target, keep_going, engine, sync);
            }

            /**
             * @brief Runs the steps on this thread through each node's host form.
             * @pre host_step_refusal() returned null for the target's plan.
             * @return The number of steps run, or the fault a step recorded.
             * @see docs/design/LAYERED_EXECUTION/RUN_PLACEMENT.md
             */
            Result<std::size_t> run_hosted(const StepTarget& target, StepPredicate keep_going,
                                           RuntimeContext& context, ExecutionEngine& engine,
                                           StepSync sync)
            {
                Internal::Execution::HostStepRun hosted(context, *engine_plan(target.plan));
                return run_in_order(hosted, target, keep_going, engine, sync);
            }

            /**
             * @brief Returns whether the graph's policy places this run on the host and the plan
             *        can run there; a refused plan is logged and stays on the device.
             * @pre target.placement is not null.
             * @see docs/design/LAYERED_EXECUTION/RUN_PLACEMENT.md
             */
            bool placed_on_host(const StepTarget& target, RuntimeContext& context,
                                const CompiledGraph& plan, std::size_t steps)
            {
                SR_ZONE(context.profile_collector(), "run.placement");
                if (target.placement->place(describe_run(plan, steps)) != RunPlacement::Host)
                    return false;
                const char* refusal = Internal::Execution::host_step_refusal(plan, context);
                if (refusal == nullptr)
                    return true;
                SR_LOG_DEBUG(K_API_LOG_CATEGORY, "A run its policy placed on the host runs on the device: {}.",
                             refusal);
                return false;
            }

            /**
             * @brief Returns the layer a blocking run of the plan takes; a replay is recorded here
             *        the first time the plan takes it.
             * @pre plan.profiling holds what this run asks for.
             * @see docs/design/GRAPH_REPLAY/README.md
             */
            ExecutionLayer choose_layer(const StepTarget& target, RuntimeContext& context,
                                        CompiledGraph& plan)
            {
                const Internal::Execution::RuntimeSettings& settings = context.settings();
                if (!target.may_chain || !plan.chain.chainable || settings.force_scheduler)
                    return ExecutionLayer::Scheduler;
                // A timed run needs one event per node, which a replay does not give.
                if (!target.may_replay || plan.profiling || settings.force_chain)
                    return ExecutionLayer::Chain;
                return Internal::Execution::prepare_replay(context, plan) ? ExecutionLayer::Replay
                                                                          : ExecutionLayer::Chain;
            }

            /**
             * @brief Runs the steps on the layer chosen for them.
             * @return The number of steps run, or the fault a step recorded.
             */
            Result<std::size_t> run_on_layer(ExecutionLayer layer, const StepTarget& target,
                                             StepPredicate keep_going, RuntimeContext& context,
                                             ExecutionEngine& engine, StepSync sync)
            {
                switch (layer)
                {
                    case ExecutionLayer::Host:
                        return run_hosted(target, keep_going, context, engine, sync);
                    case ExecutionLayer::Replay:
                        return run_replayed(target, keep_going, context, engine, sync);
                    case ExecutionLayer::Chain:
                        return run_chained(target, keep_going, context, engine, sync);
                    case ExecutionLayer::Scheduler:
                        break;
                }
                return run_scheduled(target, keep_going, engine);
            }
        } // namespace

        Result<void> run_steps(const StepTarget& target, StepPredicate keep_going,
                               RunReport& report, std::size_t expected_invocations,
                               StepSync sync)
        {
            RuntimeContext& context = Internal::ContextAccess::context(*target.context);
            SR_ZONE(context.profile_collector(), "run.steps");

            CompiledGraph& plan = *engine_plan(target.plan);
            const StepMachinery& steps = *target.steps;

            // A run that failed returned before it read the records of its last step.
            discard_faults(steps);

            // State views point at their current and next buffers before the first step.
            steps.resync();

            ExecutionEngine& engine = context.execution_engine();
            engine.reset_cancellation();

            // The run is timed when an observer is added as it starts; the plan needs no rebuild for it.
            plan.profiling = context.wants_device_timing();
            if (plan.profiling)
                engine.reset_profiling(plan, expected_invocations);

            const ExecutionMetrics before = engine.metrics();
            const Internal::Observability::TransferCounters& transfers = context.transfers();
            const std::size_t d2h_before = transfers.device_to_host();
            const std::size_t h2d_before = transfers.host_to_device();

            // A hook may write what a kernel reads, so each step ends before the next hook.
            const StepSync hooked_sync = target.hooks->empty() ? sync : StepSync::EveryStep;
            const bool hosted = target.placement != nullptr &&
                                placed_on_host(target, context, plan, expected_invocations);
            const ExecutionLayer layer = hosted ? ExecutionLayer::Host : choose_layer(target, context, plan);
            const std::uint64_t started_ns = engine.clock().now_ns();
            const Result<std::size_t> stepped =
                run_on_layer(layer, target, keep_going, context, engine, hooked_sync);
            if (!stepped)
                return make_error(stepped.error());
            const std::size_t executed = *stepped;
            const double run_seconds = static_cast<double>(engine.clock().now_ns() - started_ns) * 1e-9;

            const ExecutionMetrics after = engine.metrics();

            const std::size_t total_tasks = target.node_count * executed;
            fill_run_report(report, context, before, after, total_tasks);
            report.cancelled = engine.is_cancelled();
            report.layer = layer;

            // Only explicit transfers are counted; implicit USM migration is not.
            write_run_counters(context.profile_collector(), before, after, total_tasks,
                               transfers.host_to_device() - h2d_before,
                               transfers.device_to_host() - d2h_before);

            engine.write_run_values();
            observe_run(context, engine, plan, report.layer);
            measure_partitioned_run(context.partitioning().profiles(), target.partition, plan, executed, run_seconds);
            // Every step of the run has ended, so no plan reads the coherence maps now.
            if (context.coherence_horizon().advance(context.handle_ports().history, executed))
                fold_partition_ledger(context.partitioning().profiles(), context.settings().device_profile_file,
                                      target.partition);
            return {};
        }

        Result<void> submit_step(const StepTarget& target, AsyncRunState& state)
        {
            RuntimeContext& context = Internal::ContextAccess::context(*target.context);
            SR_ZONE(context.profile_collector(), "run.submit_step");

            ExecutionEngine& engine = context.execution_engine();
            CompiledGraph& plan = *engine_plan(target.plan);
            const StepMachinery& steps = *target.steps;

            // A step that failed returned before it read its records.
            discard_faults(steps);

            steps.resync();
            engine.reset_cancellation();
            plan.profiling = context.wants_device_timing();
            if (plan.profiling)
                engine.reset_profiling(plan);

            state.before = counters_of(engine.metrics());
            const Internal::Observability::TransferCounters& transfers = context.transfers();
            state.device_to_host_before = transfers.device_to_host();
            state.host_to_device_before = transfers.host_to_device();
            state.task_count = target.node_count;

            target.hooks->run(0);
            steps.before_step();
            target.rearm(target.owner);

            // The engine hands the observation over when the step's device work completes, not when it is waited for.
            state.layer = ExecutionLayer::Scheduler;
            state.submitted_ns = engine.clock().now_ns();
            return engine.submit_observed(plan);
        }

        Result<void> finish_step(const StepTarget& target, const AsyncRunState& state,
                                 RunReport& report)
        {
            RuntimeContext& context = Internal::ContextAccess::context(*target.context);
            SR_ZONE(context.profile_collector(), "run.finish_step");

            ExecutionEngine& engine = context.execution_engine();
            const StepMachinery& steps = *target.steps;

            if (std::optional<Error> fault = steps.take_fault())
                return make_error(std::move(*fault));
            steps.after_step();

            const ExecutionMetrics before = metrics_of(state.before);
            const ExecutionMetrics after = engine.metrics();
            fill_run_report(report, context, before, after, state.task_count);

            report.cancelled = engine.is_cancelled();
            const Internal::Observability::TransferCounters& transfers = context.transfers();
            write_run_counters(context.profile_collector(), before, after, state.task_count,
                               transfers.host_to_device() - state.host_to_device_before,
                               transfers.device_to_host() - state.device_to_host_before);

            report.layer = state.layer;
            engine.write_run_values();
            const double step_seconds = static_cast<double>(engine.clock().now_ns() - state.submitted_ns) * 1e-9;
            measure_partitioned_run(context.partitioning().profiles(), target.partition, *engine_plan(target.plan), 1,
                                    step_seconds);
            // The step has ended, so no plan reads the coherence maps now.
            if (context.coherence_horizon().advance(context.handle_ports().history, 1))
                fold_partition_ledger(context.partitioning().profiles(), context.settings().device_profile_file,
                                      target.partition);
            return {};
        }

        namespace
        {
            /**
             * @brief Readies one step of a batch entry: rearms its plan, advances the States the
             *        step before wrote, writes the entry's counts and runs the graph's hooks.
             *
             * What a hook throws is kept on the entry and cancels the run, whose nodes are skipped.
             * @param owner The BatchStep of the entry.
             * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
             */
            void prepare_batch_step(void* owner, std::size_t step)
            {
                BatchStep& entry = *static_cast<BatchStep*>(owner);
                const StepTarget& target = entry.target;
                // The plan is rearmed first, so a step whose hooks threw still ends.
                target.rearm(target.owner);
                if (step == 0)
                    entry.first_ns = run_clock(*target.context).now_ns();
                entry.started = step + 1;
                const Result<void> prepared = translate_exceptions(ErrorCode::KernelFailed, [&entry, step]()
                {
                    const StepTarget& named = entry.target;
                    if (step != 0 || entry.follows_itself)
                        named.steps->after_step();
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

            /** @brief Returns every count of a batch to its own source. */
            void clear_batch_counts(const std::vector<BatchStep>& batch) noexcept
            {
                for (const BatchStep& entry : batch)
                    for (const LateCountValue& count : entry.counts)
                        clear_entry_count(count.count);
            }
        } // namespace

        Result<void> submit_batch(std::vector<BatchStep>& batch, BatchRunState& state)
        {
            RuntimeContext& context = Internal::ContextAccess::context(*batch.front().target.context);
            SR_ZONE(context.profile_collector(), "run.submit_batch");
            for (std::size_t i = 0; i < batch.size(); ++i)
            {
                BatchStep& entry = batch[i];
                if (&Internal::ContextAccess::context(*entry.target.context) != &context)
                    return make_error(error_without_throwing(ErrorCode::InvalidArgument,
                        "RunBatch::run_async(): every graph of a batch runs on one runtime; "
                        "start a batch per runtime."));
                for (const LateCountValue& count : entry.counts)
                    if (LateCountAccess::slot(count.count) != nullptr)
                        return make_error(error_without_throwing(ErrorCode::InvalidArgument,
                            "RunBatch::add(): a count built by LateCount::from_device() takes "
                            "its value from its slot; give entry values to fixed() or "
                            "from_host() counts only."));
                entry.failure.reset();
                entry.started = 0;
                entry.first_ns = 0;
                entry.follows_itself = false;
                for (std::size_t j = 0; j < i; ++j)
                    if (batch[j].target.owner == entry.target.owner)
                        entry.follows_itself = true;
            }
            ExecutionEngine& engine = context.execution_engine();
            if (!engine.supports_asynchronous_run())
                return make_error(error_without_throwing(ErrorCode::Unsupported,
                    "RunBatch::run_async(): the active execution engine cannot start a run "
                    "without blocking; run each graph with run()."));

            std::vector<Internal::Execution::SequenceEntry> sequence;
            sequence.reserve(batch.size());
            for (BatchStep& entry : batch)
            {
                CompiledGraph& plan = *engine_plan(entry.target.plan);
                const StepMachinery& steps = *entry.target.steps;
                // A step that failed returned before it read its records.
                discard_faults(steps);
                steps.resync();
                // A batch is not timed, so no observer is handed a part of it.
                plan.profiling = false;
                sequence.push_back(Internal::Execution::SequenceEntry{
                    plan, entry.steps, Internal::Execution::StepPrelude{&entry, &prepare_batch_step}});
            }
            engine.reset_cancellation();
            state.before = counters_of(engine.metrics());
            const Internal::Observability::TransferCounters& transfers = context.transfers();
            state.device_to_host_before = transfers.device_to_host();
            state.host_to_device_before = transfers.host_to_device();
            Result<void> submitted = engine.submit_sequence(sequence);
            if (!submitted)
                clear_batch_counts(batch);
            return submitted;
        }

        Result<void> finish_batch(std::vector<BatchStep>& batch, const BatchRunState& state,
                                  RunReport& report)
        {
            RuntimeContext& context = Internal::ContextAccess::context(*batch.front().target.context);
            SR_ZONE(context.profile_collector(), "run.finish_batch");
            ExecutionEngine& engine = context.execution_engine();
            const Result<void> completed = engine.complete();
            const std::uint64_t ended_ns = engine.clock().now_ns();
            clear_batch_counts(batch);
            if (!completed)
                return make_error(completed.error());
            std::size_t total_tasks = 0;
            std::size_t total_steps = 0;
            for (BatchStep& entry : batch)
            {
                if (entry.failure)
                    return make_error(std::move(*entry.failure));
                total_tasks += entry.target.node_count * entry.started;
                total_steps += entry.started;
            }
            // Each graph closes once, at the last of its entries that started; one never started closes none.
            std::vector<bool> closes(batch.size(), false);
            for (std::size_t i = 0; i < batch.size(); ++i)
            {
                bool later = false;
                for (std::size_t j = i + 1; j < batch.size(); ++j)
                    later = later || (batch[j].target.owner == batch[i].target.owner && batch[j].started != 0);
                closes[i] = batch[i].started != 0 && !later;
            }
            for (std::size_t i = 0; i < batch.size(); ++i)
            {
                if (!closes[i])
                    continue;
                const StepMachinery& steps = *batch[i].target.steps;
                if (std::optional<Error> fault = steps.take_fault())
                    return make_error(std::move(*fault));
                steps.after_step();
            }
            const ExecutionMetrics before = metrics_of(state.before);
            const ExecutionMetrics after = engine.metrics();
            fill_run_report(report, context, before, after, total_tasks);
            report.cancelled = engine.is_cancelled();
            report.layer = ExecutionLayer::Scheduler;
            const Internal::Observability::TransferCounters& transfers = context.transfers();
            write_run_counters(context.profile_collector(), before, after, total_tasks,
                               transfers.host_to_device() - state.host_to_device_before,
                               transfers.device_to_host() - state.device_to_host_before);
            engine.write_run_values();
            // An entry's steps end where the next entry's first step starts, the last where the batch ended.
            for (std::size_t i = 0; i < batch.size(); ++i)
            {
                const BatchStep& entry = batch[i];
                if (entry.started == 0)
                    continue;
                const std::uint64_t end_ns =
                    (i + 1 < batch.size() && batch[i + 1].started != 0) ? batch[i + 1].first_ns : ended_ns;
                measure_partitioned_run(context.partitioning().profiles(), entry.target.partition,
                                        *engine_plan(entry.target.plan), entry.started,
                                        static_cast<double>(end_ns - entry.first_ns) * 1e-9);
            }
            // Every step of the batch has ended, so no plan reads the coherence maps now.
            if (context.coherence_horizon().advance(context.handle_ports().history, total_steps))
                for (std::size_t i = 0; i < batch.size(); ++i)
                    if (closes[i])
                        fold_partition_ledger(context.partitioning().profiles(),
                                              context.settings().device_profile_file, batch[i].target.partition);
            return {};
        }

        void log_dropped_outcome(const Error& error, const char* where)
        {
            SR_LOG_WARN(K_API_LOG_CATEGORY, "A step nobody waited for failed with {}: {}; its outcome is dropped at {}.",
                        to_string(error.code), error.message, where);
        }

        Result<void> complete_step(const ContextHandle& context)
        {
            return Internal::ContextAccess::context(context).execution_engine().complete();
        }

        bool step_finished(const ContextHandle& context)
        {
            return Internal::ContextAccess::context(context).execution_engine().run_finished();
        }

        bool supports_asynchronous_run(const ContextHandle& context)
        {
            return Internal::ContextAccess::context(context)
                .execution_engine().supports_asynchronous_run();
        }

        bool run_in_progress(const ContextHandle& context) noexcept
        {
            return Internal::ContextAccess::context(context).execution_engine().run_in_progress();
        }

        const Clock& run_clock(const ContextHandle& context) noexcept
        {
            return Internal::ContextAccess::context(context).execution_engine().clock();
        }

        void cancel_run(const ContextHandle& context) noexcept
        {
            Internal::ContextAccess::context(context).execution_engine().cancel();
        }
    } // namespace Detail
} // namespace SushiRuntime
