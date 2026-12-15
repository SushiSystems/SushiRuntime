/**************************************************************************/
/* scheduler_execution_engine.hpp                                         */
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
 * @file scheduler_execution_engine.hpp
 * @brief Declares SchedulerExecutionEngine, the engine that runs a graph on the task scheduler.
 * @author Mustafa Garip
 * @see modules/engine/execution/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/report/run_report.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/execution/chain_plan.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/execution/offload_host.hpp>
#include <SushiRuntime/execution/part_kernel_host.hpp>
#include <SushiRuntime/execution/remote_part_host.hpp>
#include <SushiRuntime/execution/runtime_settings.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Default work-stealing execution engine backed by TaskScheduler.
         *
         * Owns a single persistent TaskScheduler started once on construction.
         * Each execute() rearms the scheduler for a new graph run without
         * recreating worker threads. RuntimeContext::Impl shuts this engine down
         * before any queues or allocators are destroyed.
         */
        class SUSHIRUNTIME_API SchedulerExecutionEngine final : public ExecutionEngine, public OffloadHost,
                                                         public PartKernelHost,
                                                         public RemotePartHost
        {
        public:
            /**
             * @brief Constructs the engine and starts the persistent worker pool.
             * @param context The owning RuntimeContext. Must outlive this engine.
             */
            explicit SchedulerExecutionEngine(RuntimeContext& context);

            /**
             * @brief Shuts down the worker pool and waits for all threads to join.
             *
             * Called by RuntimeContext::Impl::~Impl() before any other resource
             * is destroyed, ensuring no dangling context references exist.
             */
            ~SchedulerExecutionEngine() override;

            // Non-copyable / non-movable – owns live threads.
            SchedulerExecutionEngine(const SchedulerExecutionEngine&) = delete;
            SchedulerExecutionEngine& operator=(const SchedulerExecutionEngine&) = delete;

            /**
             * @brief Executes a compiled graph synchronously on the persistent scheduler.
             * @return What submit() refused with, or what complete() returns.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] Result<void> execute(Internal::Graph::CompiledGraph& graph) override;

            /**
             * @brief Hands the graph's nodes to the installed offload coordinator, if any.
             * @pre No node of graph has been submitted.
             * @see modules/engine/execution/README.md
             */
            void prepare(Internal::Graph::CompiledGraph& graph,
                         const std::shared_ptr<const PlacementRules>& rules) override;

            using ExecutionEngine::execute; // keep the rvalue convenience overload visible

            /** @brief This engine implements the submit()/complete() split. */
            bool supports_asynchronous_run() const override { return true; }

            /**
             * @brief Starts a run on the worker pool and returns immediately.
             * @param graph Graph to run in place; it must stay alive until the matching complete()
             *        returns.
             * @return Nothing, or InvalidState when the engine is shut down or a run is already
             *         in progress, and InvalidGraph when the graph has no roots.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] Result<void> submit(Internal::Graph::CompiledGraph& graph) override;

            /**
             * @brief Starts the first step of a sequence on the worker pool and returns at once;
             *        the step before's drain call, on a pool thread, starts each later step.
             * @return What ExecutionEngine::submit_sequence() names.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] Result<void> submit_sequence(const std::vector<SequenceEntry>& entries) override;

            /**
             * @brief Blocks until every step of the submitted run finishes, then releases the engine.
             * @return Nothing, or the first failure of the run: what a task reported, or an
             *         error a device queue held for its asynchronous handler.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] Result<void> complete() override;

            /** @brief Whether the submitted run, or every step of the submitted sequence, has ended. */
            bool run_finished() override;

            /** @brief Reads the live work-stealing counters from the scheduler. */
            ExecutionMetrics metrics() const override;

            /**
             * @brief Drains inflight work and stops the worker pool.
             *
             * Idempotent — safe to call multiple times.
             */
            void shutdown() override;

            /** @brief Requests cancellation of the active run via the scheduler. */
            void cancel() noexcept override;

            /** @brief Returns the scheduler's cancel signal. */
            [[nodiscard]] const Detail::CancelSignal& cancel_signal() const noexcept override;

            /** @brief Clears the scheduler's cancellation flag for a fresh run. */
            void reset_cancellation() override;

            /**
             * @brief Turns the background thermal rebalancer on or off; safe to call between runs.
             * @see modules/engine/execution/README.md
             */
            void set_rebalancer_enabled(bool enabled) override;

            /** @brief Whether the background rebalancer is currently running. */
            bool rebalancer_enabled() const override;

            /** @brief The worker pool the scheduler actually built. */
            WorkerPool worker_pool() const override;

            /**
             * @brief Clears the worker time and resets the event ledger before a run that
             *        records timing.
             * @param expected_invocations Per-node dispatch count this run expects.
             * @see modules/engine/execution/README.md
             */
            void reset_profiling(Internal::Graph::CompiledGraph& graph, std::size_t expected_invocations) override;

            /** @brief Starts a run and hands its observation over when its sentinel completes. */
            [[nodiscard]] Result<void> submit_observed(Internal::Graph::CompiledGraph& graph) override;

            /** @brief Writes the workers' time of the run as the values worker.busy, .stealing, .polling and .idle. */
            void write_run_values() const override;

            /**
             * @brief Fills an observation with what the run captured.
             * @param observation Its layer is read; the table, records and pairings are written.
             * @see modules/engine/execution/README.md
             */
            void collect_profiling(Internal::Graph::CompiledGraph& graph,
                                   RunObservation& observation) const override;

            /**
             * @brief Reports whether a scheduled or a chained run is in progress on this engine.
             * @return True inside execute(), between submit() and the end of complete(), and
             *         while a ChainRun built on this engine's context has not finished.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] bool run_in_progress() const noexcept override;

            /**
             * @brief Marks one chained run in progress.
             * @pre Exactly one end_chained_run() follows.
             */
            void begin_chained_run() noexcept override;

            /** @brief Clears the mark one begin_chained_run() set. */
            void end_chained_run() noexcept override;

            /**
             * @brief Holds the engine idle for a change no run may see half done.
             * @return False, holding nothing, when a run is in progress; a run that starts
             *         while the hold lasts waits in submit() or begin_chained_run().
             * @pre Exactly one end_idle_change() follows a true return.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] bool begin_idle_change() noexcept override;

            /** @brief Releases the hold a true begin_idle_change() took. */
            void end_idle_change() noexcept override;

            /**
             * @brief Forwards to the scheduler's set_offload_coordinator().
             * @pre No run is in flight.
             * @param offload Not owned; null removes the installed one.
             */
            void install_offload(Internal::Graph::OffloadCoordinator* offload) override;

            /** @brief Returns the sink an offload coordinator hands its nodes back to. */
            [[nodiscard]] Internal::Graph::OffloadSink& offload_sink() noexcept override;

            /**
             * @brief Forwards to the scheduler's set_part_kernels().
             * @pre No run is in flight.
             * @param kernels Not owned; null removes the installed ones.
             */
            void install_part_kernels(const PartKernels* kernels) noexcept override;

            /** @brief Forwards to the scheduler's set_remote_part_runner(). */
            void install_remote_parts(Internal::Graph::RemotePartRunner* runner) override;

        private:
            struct Impl;
            sushi_ptr<Impl> impl_;
        };
    } // namespace Internal::Execution
} // namespace SushiRuntime
