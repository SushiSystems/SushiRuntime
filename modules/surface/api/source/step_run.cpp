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
 * @brief Implements the books of a run of a built plan: blocking, one asynchronous step, a batch.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
 */

#include <SushiRuntime/api/detail/step_run.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>
#include <vector>

#include <SushiRuntime/api/api_log_category.hpp>
#include <SushiRuntime/api/detail/dropped_outcome.hpp>
#include <SushiRuntime/api/detail/late_count_resolution.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/core/cancel_signal.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/error_translation.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/execution/runs_in_flight.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/execution/runtime_settings.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/observability/transfer_counters.hpp>
#include <SushiRuntime/partition_session/partition_sessions.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/report/run_observer.hpp>
#include <SushiRuntime/report/run_report.hpp>

#include <SushiRuntime/engine_handles/plan_access.hpp>
#include "batch_run.hpp"
#include "batch_steps.hpp"
#include "in_order_batch_run.hpp"
#include "layer_choice.hpp"
#include "layer_steps.hpp"
#include "partition_measure.hpp"
#include "run_report_builder.hpp"
#include "scheduled_batch_run.hpp"

namespace SushiRuntime
{
    namespace Detail
    {
        namespace
        {
            using Internal::Execution::ExecutionEngine;
            using Internal::Execution::ExecutionMetrics;
            using Internal::Execution::K_LISTS_RUNS_IN_FLIGHT;
            using Internal::Execution::PlanInFlight;
            using Internal::Execution::RunEnd;
            using Internal::Execution::RunsInFlight;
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

            /** @brief Returns whether the StepMachinery at @p steps advances the State of @p view. */
            bool advances_state(const void* steps, const void* view)
            {
                return static_cast<const StepMachinery*>(steps)->advances(view);
            }

            /** @brief Returns whether the run submitted to the engine at @p engine ended. */
            [[maybe_unused]] bool engine_run_ended(void* engine)
            {
                return static_cast<ExecutionEngine*>(engine)->run_finished();
            }

            /** @brief Returns whether the BatchRun at @p run ended. */
            [[maybe_unused]] bool batch_run_ended(void* run)
            {
                return static_cast<BatchRun*>(run)->has_ended();
            }

            /**
             * @brief Names the plan of a run for the check of the host accesses made during it.
             * @param repeats Whether the run may take a second step of the plan.
             * @param ended Tells whether a submitted run has ended; left out for a driven run.
             */
            PlanInFlight plan_in_flight(const StepTarget& target, bool repeats,
                                        RunEnd ended = {}) noexcept
            {
                return PlanInFlight{engine_plan(target.plan),
                                    Internal::Execution::StateAdvances{target.steps, &advances_state},
                                    repeats, ended};
            }

            /** @brief Lists a blocking run in flight while it lives, in a build that lists runs. */
            class DrivenRun final
            {
                public:
                    /** @brief Lists @p plan as a run the calling thread drives. */
                    DrivenRun(RunsInFlight& runs, const PlanInFlight& plan) : runs_(runs)
                    {
                        if constexpr (K_LISTS_RUNS_IN_FLIGHT)
                            runs_.add_driven(plan);
                    }

                    /** @brief Drops the run. */
                    ~DrivenRun()
                    {
                        if constexpr (K_LISTS_RUNS_IN_FLIGHT)
                            runs_.remove_driven();
                    }

                    DrivenRun(const DrivenRun&) = delete;
                    DrivenRun& operator=(const DrivenRun&) = delete;

                private:
                    /** @brief The list the run is on. */
                    RunsInFlight& runs_;
            };

            /** @brief Drops the submitted run from the list when the wait for it ends. */
            class SubmittedRunEnd final
            {
                public:
                    /** @brief Binds the list the run is on. */
                    explicit SubmittedRunEnd(RunsInFlight& runs) noexcept : runs_(runs)
                    {

                    }

                    /** @brief Drops the run, whatever the wait returned or threw. */
                    ~SubmittedRunEnd()
                    {
                        if constexpr (K_LISTS_RUNS_IN_FLIGHT)
                            runs_.remove_submitted();
                    }

                    SubmittedRunEnd(const SubmittedRunEnd&) = delete;
                    SubmittedRunEnd& operator=(const SubmittedRunEnd&) = delete;

                private:
                    /** @brief The list the run is on. */
                    RunsInFlight& runs_;
            };

            /**
             * @brief Returns the run of a batch on the layers its entries allow, not started yet.
             */
            OwnedBatchRun make_batch_run(RuntimeContext& context, std::vector<BatchStep>& batch)
            {
                if (choose_batch_layers(batch, context))
                    return OwnedBatchRun(new InOrderBatchRun(context));
                return OwnedBatchRun(new ScheduledBatchRun(context.execution_engine()));
            }

            /**
             * @brief Writes the steps each layer of a batch ran, and the layer of the batch, which
             *        is a replay only when every step was replayed.
             */
            void report_batch_layers(const std::vector<BatchStep>& batch, RunReport& report)
            {
                report.layer = batch.front().layer;
                for (const BatchStep& entry : batch)
                {
                    add_layer_steps(report.layer_steps, entry.layer, entry.started);
                    if (entry.started != 0 && entry.layer != ExecutionLayer::Replay)
                        report.layer = entry.layer;
                }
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
            const ExecutionLayer layer = choose_run_layer(target, context, plan, expected_invocations);
            const bool repeats = sync != StepSync::AtEnd || expected_invocations != 1;
            const DrivenRun driven(context.runs_in_flight(), plan_in_flight(target, repeats));
            const std::uint64_t started_ns = engine.clock().now_ns();
            const Result<SteppedRun> stepped =
                run_layer_steps(layer, target, keep_going, context, engine, hooked_sync,
                                expected_invocations);
            if (!stepped)
                return make_error(stepped.error());
            const std::size_t executed = stepped->steps;
            const double run_seconds = static_cast<double>(engine.clock().now_ns() - started_ns) * 1e-9;

            const ExecutionMetrics after = engine.metrics();

            const std::size_t total_tasks = target.node_count * executed;
            fill_run_report(report, context, before, after, total_tasks);
            report.cancelled = stepped->is_cut_short;
            report.layer = layer;
            add_layer_steps(report.layer_steps, layer, executed);
            report.replay = stepped->replay;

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

            if constexpr (K_LISTS_RUNS_IN_FLIGHT)
                context.runs_in_flight().reserve(1);

            // The engine hands the observation over when the step's device work completes, not when it is waited for.
            state.layer = ExecutionLayer::Scheduler;
            state.submitted_ns = engine.clock().now_ns();
            Result<void> submitted = engine.submit_observed(plan);
            if constexpr (K_LISTS_RUNS_IN_FLIGHT)
                if (submitted)
                    context.runs_in_flight().add_submitted(
                        plan_in_flight(target, false, RunEnd{&engine, &engine_run_ended}));
            return submitted;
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

            report.cancelled = engine.cancel_signal().is_cancelled();
            const Internal::Observability::TransferCounters& transfers = context.transfers();
            write_run_counters(context.profile_collector(), before, after, state.task_count,
                               transfers.host_to_device() - state.host_to_device_before,
                               transfers.device_to_host() - state.device_to_host_before);

            report.layer = state.layer;
            add_layer_steps(report.layer_steps, state.layer, 1);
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
                entry.previous = i == 0 ? nullptr : &batch[i - 1];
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

            for (const BatchStep& entry : batch)
            {
                const StepMachinery& steps = *entry.target.steps;
                // A step that failed returned before it read its records.
                discard_faults(steps);
                steps.resync();
                // A batch is not timed, so no observer is handed a part of it.
                engine_plan(entry.target.plan)->profiling = false;
            }
            // Making the run records its replays, and a cancel sent meanwhile counts.
            engine.reset_cancellation();
            state.run = make_batch_run(context, batch);
            state.before = counters_of(engine.metrics());
            const Internal::Observability::TransferCounters& transfers = context.transfers();
            state.device_to_host_before = transfers.device_to_host();
            state.host_to_device_before = transfers.host_to_device();
            if constexpr (K_LISTS_RUNS_IN_FLIGHT)
                context.runs_in_flight().reserve(batch.size());
            Result<void> started = state.run->start(batch);
            if (!started)
                clear_batch_counts(batch);
            else if constexpr (K_LISTS_RUNS_IN_FLIGHT)
                for (const BatchStep& entry : batch)
                    context.runs_in_flight().add_submitted(
                        plan_in_flight(entry.target, entry.steps > 1 || entry.follows_itself,
                                       RunEnd{state.run.get(), &batch_run_ended}));
            return started;
        }

        void BatchRunDeleter::operator()(BatchRun* run) const noexcept
        {
            delete run;
        }

        bool batch_finished(const BatchRunState& state)
        {
            return state.run->has_ended();
        }

        Result<void> finish_batch(std::vector<BatchStep>& batch, const BatchRunState& state,
                                  RunReport& report)
        {
            RuntimeContext& context = Internal::ContextAccess::context(*batch.front().target.context);
            SR_ZONE(context.profile_collector(), "run.finish_batch");
            ExecutionEngine& engine = context.execution_engine();
            const Result<void> completed = [&context, &state]()
            {
                const SubmittedRunEnd ended(context.runs_in_flight());
                return state.run->finish();
            }();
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
            report.cancelled = state.run->was_cut_short();
            report_batch_layers(batch, report);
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
            RuntimeContext& runtime = Internal::ContextAccess::context(context);
            const SubmittedRunEnd ended(runtime.runs_in_flight());
            return runtime.execution_engine().complete();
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
