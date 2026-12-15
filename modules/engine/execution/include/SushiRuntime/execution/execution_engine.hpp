/**************************************************************************/
/* execution_engine.hpp                                                   */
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
 * @file execution_engine.hpp
 * @brief Declares ExecutionEngine, the interface that runs a CompiledGraph.
 * @author Mustafa Garip
 * @see modules/engine/execution/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>
#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/report/run_observer.hpp>
#include <SushiRuntime/report/run_report.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/execution/chain_plan.hpp>
// runtime_settings.hpp is a leaf header, so this include creates no cycle.
#include <SushiRuntime/execution/runtime_settings.hpp>

namespace SushiRuntime
{
    class PlacementRules;

    /** @brief Declares the core types this header names only by reference. */
    namespace Detail
    {
        class CancelSignal;
    }

    
    namespace Internal::Execution
    {
        class RuntimeContext;

        /**
         * @brief Cumulative scheduler counters, snapshotted to report a run.
         *
         * Counts are lifetime totals of the persistent scheduler; callers take
         * a before/after difference to attribute a single run. Steal counts split
         * by NUMA distance (node-local vs cross-node), which the fluent RunReport
         * surfaces as intra/inter-NUMA steals.
         */
        struct ExecutionMetrics
        {
            std::size_t local_steals = 0;       /**< Successful steals from a node-local victim. */
            std::size_t remote_steals = 0;      /**< Successful steals that crossed NUMA nodes. */
            std::size_t tasks_completed = 0;    /**< Tasks completed across all workers. */
            std::size_t tasks_offloaded = 0;    /**< Dispatches an offload coordinator took. */
            std::size_t tasks_funnelled = 0;    /**< Dispatches a submit funnel took. */
        };

        /**
         * @brief Names the call an engine makes before each step of one sequence entry.
         *
         * The call must rearm the entry's plan; with no call the engine calls
         * CompiledGraph::rearm() itself.
         * @see modules/engine/execution/README.md
         */
        struct StepPrelude
        {
            void* owner = nullptr;                                 /**< Handed back to call. */
            void (*call)(void* owner, std::size_t step) = nullptr; /**< Takes the entry's zero-based step; must not throw. */
        };

        /**
         * @brief Names one plan of a sequence and how many steps it runs.
         * @pre An entry with no prelude names a plan after CompiledGraph::capture_base_state().
         * @see modules/engine/execution/README.md
         */
        struct SequenceEntry
        {
            Internal::Graph::CompiledGraph& graph; /**< The plan; it outlives the sequence. */
            std::size_t steps;                     /**< Steps the plan runs; at least 1. */
            StepPrelude prelude{};                 /**< Called before each of its steps. */
        };

        /**
         * @brief Declares how a compiled graph is run, apart from TaskGraph, which builds it.
         *
         * ChainRun and the surface reach the engine through this interface alone. An engine that
         * runs offload also implements OffloadHost, which RuntimeContext holds beside it.
         * @see modules/engine/execution/README.md
         */
        class SUSHIRUNTIME_API ExecutionEngine
        {
        public:
            virtual ~ExecutionEngine() = default;

            /**
             * @brief Cumulative scheduler counters for this engine.
             *
             * Default returns zeros so non-instrumented engines and test doubles
             * need not implement it. The work-stealing engine overrides it.
             *
             * @return Lifetime totals; diff two snapshots to measure one run.
             */
            virtual ExecutionMetrics metrics() const { return {}; }

            /**
             * @brief Readies a freshly compiled graph for this engine, once, before it runs.
             *
             * Does nothing by default; the work-stealing engine has the coordinator mark nodes.
             * @pre No node of graph has been submitted.
             * @param rules The rules of the snapshot the graph was compiled against.
             * @see modules/engine/execution/README.md
             */
            virtual void prepare(Internal::Graph::CompiledGraph& /*graph*/,
                                 const std::shared_ptr<const PlacementRules>& /*rules*/)
            {
            }

            /**
             * @brief Runs a compiled graph in place and blocks until completion.
             * @param graph The graph to run. Before it runs again, CompiledGraph::rearm() restores
             *        its nodes' per-run state from what capture_base_state() recorded.
             * @return Nothing, or why the run did not start or what its first failed task
             *         reported.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] virtual Result<void> execute(Internal::Graph::CompiledGraph& graph) = 0;

            /**
             * @brief Runs a temporary compiled graph once and discards it.
             * @return What execute() returns for the graph.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] Result<void> execute(Internal::Graph::CompiledGraph&& graph);

            /**
             * @brief Returns whether this engine can start a run without blocking.
             * @return True when submit()/complete() are implemented.
             * @see modules/engine/execution/README.md
             */
            virtual bool supports_asynchronous_run() const { return false; }

            /**
             * @brief Returns whether a run submits a node's queue body to a device queue; false for an engine
             *        that runs every node on the host, where a node with only a queue form cannot run.
             */
            [[nodiscard]] virtual bool runs_queue_bodies() const noexcept { return true; }

            /**
             * @brief Starts a run and returns immediately, without waiting.
             * @pre supports_asynchronous_run() is true. Exactly one complete() follows a
             *      submit() that returned a value, and the plan stays alive until it returns.
             * @return Nothing, or InvalidState when the engine is shut down or a run is already
             *         in progress, and InvalidGraph when the graph has no roots.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] virtual Result<void> submit(Internal::Graph::CompiledGraph& graph) = 0;

            /**
             * @brief Starts the steps of every entry, in list order, as one pending run.
             * @pre Exactly one complete() follows a call that returned a value; every plan stays
             *      alive until it returns.
             * @return Nothing; Unsupported by default; InvalidState as submit() returns it;
             *         InvalidGraph for an empty list, an entry of no step or a plan with no root.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] virtual Result<void> submit_sequence(const std::vector<SequenceEntry>& /*entries*/)
            {
                return make_error(Error{ErrorCode::Unsupported,
                                        "ExecutionEngine::submit_sequence(): this engine cannot run "
                                        "a sequence of plans as one run."});
            }

            /**
             * @brief Blocks until the run started by submit() or submit_sequence() has finished.
             * @pre supports_asynchronous_run() is true and the start returned a value.
             * @return Nothing, or the first failure of the run; a sequence starts no step after
             *         a failed or cancelled one.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] virtual Result<void> complete() = 0;

            /**
             * @brief Returns whether a submitted run has already finished, without waiting.
             * @return True once the completion sentinel has reported in, or when no run is in
             *        flight.
             * @see modules/engine/execution/README.md
             */
            virtual bool run_finished() { return true; }

            /**
             * @brief Signals the engine to stop accepting new work and drain active tasks.
             *
             * Safe to call from any thread. Blocks until all inflight work is complete.
             */
            virtual void shutdown() = 0;

            /**
             * @brief Requests cancellation of the active run. Thread-safe.
             *
             * The in-flight execute() drains remaining work and returns; a multi-step
             * driver then stops launching further steps. Default no-op so test
             * doubles need not implement it.
             */
            virtual void cancel() noexcept
            {

            }

            /**
             * @brief Returns the signal cancel() sets and reset_cancellation() clears; a step loop
             *        takes it once per run and reads it with one atomic load.
             */
            [[nodiscard]] virtual const Detail::CancelSignal& cancel_signal() const noexcept = 0;

            /**
             * @brief Clears cancellation state at the start of a fresh run.
             *
             * Called by the driver before the first step so a prior cancelled run
             * does not poison the next. Default no-op.
             */
            virtual void reset_cancellation()
            {

            }

            /**
             * @brief Turns the background thermal rebalancer on or off, if any.
             *
             * Default no-op so engines without a rebalancer (and test doubles) need
             * not implement it. @param enabled True to run it, false to stop it.
             */
            virtual void set_rebalancer_enabled(bool /*enabled*/)
            {

            }

            /** @brief Whether a background rebalancer is running. Default false. */
            virtual bool rebalancer_enabled() const { return false; }

            /**
             * @brief Returns the worker pool this engine built; an empty pool by default.
             * @see modules/engine/execution/README.md
             */
            virtual WorkerPool worker_pool() const { return {}; }

            /**
             * @brief Clears the event ledger and the worker time before a run that records timing.
             * @param expected_invocations Per-node dispatch count the caller expects; sizes the
             *        ledger.
             * @see modules/engine/execution/README.md
             */
            virtual void reset_profiling(Internal::Graph::CompiledGraph& /*graph*/,
                                         std::size_t /*expected_invocations*/ = 1)
            {

            }

            /**
             * @brief Starts a run as submit() does and hands its observation to the context's observers
             *        when the run's device work completes, on the thread that learns it.
             *
             * Default calls submit(), so an engine with no observation hands nothing over.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] virtual Result<void> submit_observed(Internal::Graph::CompiledGraph& graph)
            {
                return submit(graph);
            }

            /**
             * @brief Writes the values only the engine sees, such as its workers' time, into the run's
             *        period; does nothing by default. Called once per run, with or without an observer.
             */
            virtual void write_run_values() const
            {

            }

            /**
             * @brief Fills an observation with what a run that recorded timing captured.
             *
             * Default no-op. Takes the plan's records, device clock pairings, node table and drop counts.
             * @param observation Its layer is set by the caller; the rest is filled here.
             * @see modules/engine/execution/README.md
             */
            virtual void collect_profiling(Internal::Graph::CompiledGraph& /*graph*/,
                                           RunObservation& /*observation*/) const
            {

            }

            /**
             * @brief Reports whether a run handed to this engine has not been collected yet.
             *
             * Default returns false, so engines that keep no such record and test doubles
             * need not implement it. Any thread may call it.
             * @return True from the start of a run until its completing call returns.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] virtual bool run_in_progress() const noexcept { return false; }

            /**
             * @brief Returns the clock a run on this engine is timed against.
             *
             * Default returns a SteadyClock, so engines that time nothing themselves and test
             * doubles need not implement it. Any thread may call it.
             * @return A reference valid for the engine's lifetime.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] virtual const Clock& clock() const noexcept
            {
                static const SteadyClock steady;
                return steady;
            }

            /**
             * @brief Marks one chained run in progress; does nothing by default.
             * @pre Exactly one end_chained_run() follows.
             * @see modules/engine/execution/README.md
             */
            virtual void begin_chained_run() noexcept
            {

            }

            /** @brief Clears the mark one begin_chained_run() set; does nothing by default. */
            virtual void end_chained_run() noexcept
            {

            }
        };
    } // namespace Internal::Execution
} // namespace SushiRuntime
