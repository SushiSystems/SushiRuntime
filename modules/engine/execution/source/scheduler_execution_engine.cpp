/**************************************************************************/
/* scheduler_execution_engine.cpp                                         */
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
 * @file scheduler_execution_engine.cpp
 * @brief Runs compiled graphs on a persistent scheduler and reports their profiling.
 * @author Mustafa Garip
 */

#include <atomic>
#include <thread>
#include <memory>
#include <mutex>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <chrono>
#include <optional>
#include <utility>
#include <vector>

#include <sycl/sycl.hpp>
#include <SushiRuntime/core/cancel_signal.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/memory/device_access_gate.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/report/run_observer.hpp>
#include <SushiRuntime/execution/dropped_dispatches.hpp>
#include <SushiRuntime/execution/run_failures.hpp>
#include <SushiRuntime/execution/execution_log_category.hpp>
#include <SushiRuntime/sycl/event_wait.hpp>
#include <SushiRuntime/sycl/sycl_compat.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/machine/worker_pool.hpp>
#include <SushiRuntime/scheduler/workload_coordinator.hpp>
#include <SushiRuntime/scheduler/thermal_proxy_strategy.hpp>
#include <SushiRuntime/scheduler/task_scheduler.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/execution/runtime_settings.hpp>
#include <SushiRuntime/execution/run_marker.hpp>
#include <SushiRuntime/execution/scheduler_execution_engine.hpp>

#include "run_observation_fill.hpp"
#include "run_sequence.hpp"

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Holds a reusable completion gate for a graph run (modules/engine/execution/README.md).
         */
        struct CompletionLatch
        {
            std::mutex              mutex;          /**< Guards the fields below. */
            std::condition_variable cv;            /**< Signalled when the run quiesces. */
            bool                    done = false;   /**< True once the sentinel reported in. */
            std::optional<Error>    error;          /**< First failure of the finished run. */

            /** @brief Clears the gate for the next step before roots are submitted. */
            void reset()
            {
                std::lock_guard<std::mutex> lock(mutex);
                done = false;
                error.reset();
            }

            /**
             * @brief Publishes a finished run's outcome and wakes the waiter.
             * @param failure The first failure of the run, or nothing when no task failed.
             */
            void signal(std::optional<Error> failure)
            {
                {
                    std::lock_guard<std::mutex> lock(mutex);
                    error = std::move(failure);
                    done = true;
                }
                cv.notify_one();
            }

            /** @brief Takes the published failure, leaving none. */
            std::optional<Error> take_error()
            {
                std::lock_guard<std::mutex> lock(mutex);
                std::optional<Error> taken = std::move(error);
                error.reset();
                return taken;
            }

            /** @brief Blocks the caller until signal() reports the run done. */
            void wait()
            {
                std::unique_lock<std::mutex> lock(mutex);
                cv.wait(lock, [this] { return done; });
            }

            /**
             * @brief Reports whether the run has finished, without blocking.
             *
             * The asynchronous path's way of asking "would waiting stall me?", so a
             * caller can choose between overlapping more work and settling up.
             * @return True once signal() has published an outcome.
             */
            bool poll()
            {
                std::lock_guard<std::mutex> lock(mutex);
                return done;
            }
        };

        namespace
        {
            /**
             * @brief Clears the scheduled-run bit of a run marker on scope exit, unless disarmed.
             * @see modules/engine/execution/README.md
             */
            class ScheduledRunRelease
            {
                public:
                    /** @brief Binds the guard to @p marker, whose scheduled-run bit is set. */
                    explicit ScheduledRunRelease(RunMarker& marker) noexcept
                        : marker_(&marker)
                    {

                    }

                    /** @brief Clears the bit unless disarm() was called. */
                    ~ScheduledRunRelease()
                    {
                        if (marker_)
                            marker_->end_scheduled();
                    }

                    ScheduledRunRelease(const ScheduledRunRelease&) = delete;
                    ScheduledRunRelease& operator=(const ScheduledRunRelease&) = delete;
                    ScheduledRunRelease(ScheduledRunRelease&&) = delete;
                    ScheduledRunRelease& operator=(ScheduledRunRelease&&) = delete;

                    /** @brief Leaves the bit set for the scope that ends the run. */
                    void disarm() noexcept
                    {
                        marker_ = nullptr;
                    }

                private:
                    /** @brief The marker to clear; null once disarmed. */
                    RunMarker* marker_;
            };
        } // namespace


        /**
         * @brief Owns the scheduler, completion gate and rebalancer (modules/engine/execution/README.md).
         */
        struct SchedulerExecutionEngine::Impl : public RefCounted
        {
            /** @brief Persistent scheduler that survives multiple graph executions. */
            SushiRuntime::Internal::Scheduler::TaskScheduler scheduler;

            /** @brief The context's device queues, asked for their asynchronous errors. */
            Internal::Device::DeviceQueueSet& devices;

            /** @brief The context whose observers a completed run is reported to. */
            RuntimeContext& context;

            /** @brief Open from submit() to the end of complete(); null when the guard is off. */
            Internal::Memory::DeviceAccessGate* const device_gate;

            /** @brief Set by submit_observed(); the run's sentinel hands the observation over and clears it. */
            std::atomic<bool> observe_on_completion{false};

            /** @brief Reusable per-step completion gate. */
            CompletionLatch completion;
            std::unique_ptr<SushiRuntime::Internal::Scheduler::WorkloadCoordinator> rebalancer;

            /** @brief Whether the background rebalancer should be running. */
            std::atomic<bool> rebalancer_on{false};

            /** @brief Guards against double-shutdown. */
            std::atomic<bool> is_shutdown{false};

            /**
             * @brief Counts the runs in progress: the scheduled run and each live chained run.
             * @see modules/engine/execution/README.md
             */
            RunMarker run_marker;

            /** @brief The sequence the run in progress walks; inactive for a run of one plan. */
            RunSequence sequence;

            /** @brief Whether the run in progress is a sequence; read and written by the caller's thread. */
            bool sequence_submitted = false;

            /** @brief Signalled with the sequence's first failure once no further step starts. */
            CompletionLatch sequence_done;

            /**
             * @brief Constructs the internal implementation.
             *
             * Starts the task scheduler and workload rebalancer.
             *
             * @param context The runtime context to attach to.
             */
            Impl(RuntimeContext& context)
                : scheduler(worker_pool_settings(context.settings()), context.topology(),
                            context.devices(), context.memory(), context.handle_ports().residency_reader,
                            context.profile_collector()),
                  devices(context.devices()),
                  context(context),
                  device_gate(context.device_access_gate())
            {
                scheduler.start();

                // The coordinator always exists and is off by default (modules/engine/execution/README.md).
                rebalancer = std::make_unique<SushiRuntime::Internal::Scheduler::WorkloadCoordinator>(
                    scheduler,
                    scheduler,
                    std::make_unique<SushiRuntime::Internal::Scheduler::ThermalProxyStrategy>()
                );

                if (context.settings().rebalancer)
                {
                    rebalancer_on.store(true, std::memory_order_relaxed);
                    rebalancer->start();
                    SR_LOG_INFO(K_EXECUTION_LOG_CATEGORY, "Workload rebalancer started.");
                }
            }

            ~Impl() override
            {
                do_shutdown();
            }

            /**
             * @brief Performs the actual shutdown sequence.
             *
             * Stops the rebalancer and worker pool, avoiding multiple shutdown calls.
             */
            void do_shutdown()
            {
                if (rebalancer) rebalancer->stop();
                
                bool expected = false;
                if (!is_shutdown.compare_exchange_strong(expected, true,
                                                         std::memory_order_acq_rel))
                    return;

                SR_LOG_INFO(K_EXECUTION_LOG_CATEGORY, "Shutting down worker pool.");
                scheduler.stop();
                SR_LOG_INFO(K_EXECUTION_LOG_CATEGORY, "All workers joined.");
            }

            /**
             * @brief Records whether the run about to start is a sequence, whose steps the
             *        scheduler's drain call starts.
             * @pre The caller holds the scheduled-run bit and no step is open.
             */
            void begin_run(bool sequenced) noexcept
            {
                sequence_submitted = sequenced;
                scheduler.set_drain_call(sequenced ? &Impl::drained : nullptr, this);
            }

            /**
             * @brief Arms the pool for one step of @p graph and submits its roots.
             * @pre The caller holds the scheduled-run bit and no step is open.
             * @see modules/engine/execution/README.md
             */
            void open_round(Internal::Graph::CompiledGraph& graph, bool sequenced);

            /**
             * @brief Waits for the open step, drains the pool and the queues' errors.
             * @return Nothing, or the first failure of the step.
             * @see modules/engine/execution/README.md
             */
            [[nodiscard]] Result<void> close_round();

            /**
             * @brief Starts the next step of the sequence once the step before is finalized, or
             *        ends the sequence after its last, a failed or a cancelled step.
             *
             * Runs on the thread that retired the step's last task; it waits on nothing.
             * @see modules/engine/execution/README.md
             */
            void step_forward() noexcept;

            /** @brief Forwards the scheduler's drain call to step_forward(). */
            static void drained(void* impl) noexcept
            {
                static_cast<Impl*>(impl)->step_forward();
            }
        };

        void SchedulerExecutionEngine::Impl::open_round(Internal::Graph::CompiledGraph& graph, bool sequenced)
        {
            // TRACE, not INFO: a run happens once per replayed step (modules/engine/execution/README.md).
            SR_LOG_TRACE(K_EXECUTION_LOG_CATEGORY, "Executing graph ({} root nodes).", graph.roots.size());

            // The sentinel's host_work is wired once per plan (modules/engine/execution/README.md).
            if (!graph.sentinel->host_work)
            {
                graph.sentinel->metadata.name = "graph_completion_sentinel";
                graph.sentinel->is_sentinel   = true;
                graph.sentinel->mode          = SushiRuntime::Internal::Scheduler::Task::ExecutionMode::Host;

                auto* latch     = &completion;
                auto* sched_ptr = &scheduler;
                Impl* const impl = this;
                Internal::Graph::CompiledGraph* const plan = &graph;
                graph.sentinel->host_work =
                    [latch, sched_ptr, impl, plan]
                    (sycl::queue&, const std::vector<sycl::event>& dependencies) -> sycl::event
                    {
                        // Deps are waited, then the latch is signalled (modules/engine/execution/README.md).
                        const sycl::event no_event{};
                        for (auto e : dependencies)
                            if (e != no_event)
                                SYCL::wait(e);

                        // The run's own answer, stored when it was armed, so a plan needs no rewiring for timing.
                        const bool profiling = plan->profiling;

                        // The outcome is read before re-arming clears it (modules/engine/execution/README.md).
                        std::optional<Error> failure = sched_ptr->run_error();

                        // Every record of the run is written before its successors ran, so the ledger is whole here.
                        if (impl->observe_on_completion.exchange(false, std::memory_order_acq_rel) && !failure)
                        {
                            RunObservation& observation = plan->observation;
                            observation.layer = ExecutionLayer::Scheduler;
                            if (profiling)
                                fill_observation(*plan, observation);
                            else
                                clear_observation(*plan, observation);
                            plan->part_records = sched_ptr->take_part_records();
                            impl->context.notify_run(observation);
                        }

                        // The pool stays armed through the drain tail (modules/engine/execution/README.md).
                        sched_ptr->arm_for_execution(profiling);

                        // Every other node precedes the sentinel, so the run ends at its reap.
                        sched_ptr->close_run();
                        latch->signal(std::move(failure));
                        return {};
                    };
            }

            // The latch is reset before roots are submitted (modules/engine/execution/README.md).
            completion.reset();
            // A sequence is not timed: its ledger was cleared once, on the caller's thread.
            const bool profiling = !sequenced && graph.profiling;
            if (!sequenced)
                scheduler.set_profiling_ledger(profiling ? &graph.profiling_ledger : nullptr);
            scheduler.arm_for_execution(profiling);
            // The step counter advances here, not in arm_for_execution() (modules/engine/execution/README.md).
            scheduler.advance_dispatch_step();

            // One batched injector pass submits every root (modules/engine/execution/README.md).
            scheduler.submit_batch(graph.roots);
        }

        Result<void> SchedulerExecutionEngine::Impl::close_round()
        {
            {
                SR_ZONE_FINE(context.profile_collector(), "run.wait.latch");
                if (sequence_submitted)
                    sequence_done.wait();
                else
                    completion.wait();
            }

            // The pool drains before the caller may destroy the graph (modules/engine/execution/README.md).
            {
                SR_ZONE_FINE(context.profile_collector(), "run.wait.quiesce");
                scheduler.wait_quiescent();
            }

            // The pool is disarmed here, under the submission guard (modules/engine/execution/README.md).
            scheduler.disarm();

            // The queues are drained of their asynchronous errors whether or not a task failed.
            Result<void> raised;
            {
                SR_ZONE_FINE(context.profile_collector(), "run.wait.errors");
                raised = devices.raise_asynchronous_errors();
            }

            if (completion.error || sequence_done.error)
                SR_LOG_ERROR(K_EXECUTION_LOG_CATEGORY, "Graph execution aborted due to a task error.");
            else if (!raised)
                SR_LOG_ERROR(K_EXECUTION_LOG_CATEGORY, "Graph execution failed: a device queue reported an asynchronous "
                             "error.");
            else
                SR_LOG_TRACE(K_EXECUTION_LOG_CATEGORY, "Graph execution completed."); // per step; see open_round()

            std::optional<Error> failure = sequence_submitted ? sequence_done.take_error() : completion.take_error();
            sequence_submitted = false;
            sequence.clear();
            return merge_run_failures(std::move(failure), std::move(raised));
        }

        void SchedulerExecutionEngine::Impl::step_forward() noexcept
        {
            // Every node of the step is finalized here, so its plan may be rearmed for the next.
            std::optional<Error> failure = completion.take_error();
            // A queue's asynchronous error of this step ends the sequence, as a task's failure does.
            if (!failure)
            {
                Result<void> raised = devices.raise_asynchronous_errors();
                if (!raised)
                    failure = std::move(raised.error());
            }
            if (failure || scheduler.cancel_signal().is_cancelled() || !sequence.advance())
            {
                sequence_done.signal(std::move(failure));
                return;
            }
            sequence.prepare_step();
            open_round(sequence.graph(), true);
        }

        /**
         * @brief Constructs an SchedulerExecutionEngine.
         *
         * @param context The runtime context the engine is bound to.
         */
        SchedulerExecutionEngine::SchedulerExecutionEngine(RuntimeContext& context)
            : impl_(make_sushi<Impl>(context))
        {

        }

        /**
         * @brief Destroys the SchedulerExecutionEngine.
         *
         * Ensures that the engine is shut down before destruction.
         */
        SchedulerExecutionEngine::~SchedulerExecutionEngine()
        {
            // Pimpl destructor will call do_shutdown() if not already done.
        }

        /**
         * @brief Shuts down the execution engine.
         *
         * Stops the task scheduler and the workload rebalancer gracefully.
         */
        void SchedulerExecutionEngine::shutdown()
        {
            impl_->do_shutdown();
        }

        /**
         * @brief Requests cancellation of the active run.
         *
         * Forwards to the scheduler, which makes remaining tasks drain without
         * executing while the sentinel still fires, so the blocked execute()
         * returns promptly.
         */
        void SchedulerExecutionEngine::cancel() noexcept
        {
            impl_->scheduler.request_cancellation();
        }

        /**
         * @brief Returns the scheduler's cancel signal, which cancel() sets and
         *        reset_cancellation() clears.
         */
        const Detail::CancelSignal& SchedulerExecutionEngine::cancel_signal() const noexcept
        {
            return impl_->scheduler.cancel_signal();
        }

        /**
         * @brief Clears the cancellation flag so the next run starts clean.
         */
        void SchedulerExecutionEngine::reset_cancellation()
        {
            impl_->scheduler.reset_cancellation();
        }

        /**
         * @brief Turns the background thermal rebalancer on or off.
         *
         * start()/stop() are idempotent on the coordinator, so toggling is safe.
         * The flag records intent for rebalancer_enabled() without reaching into the
         * coordinator's internal state.
         */
        void SchedulerExecutionEngine::set_rebalancer_enabled(bool enabled)
        {
            if (!impl_->rebalancer) return;
            impl_->rebalancer_on.store(enabled, std::memory_order_relaxed);
            if (enabled) impl_->rebalancer->start();
            else         impl_->rebalancer->stop();
        }

        /**
         * @brief Reports whether the background rebalancer is currently running.
         */
        bool SchedulerExecutionEngine::rebalancer_enabled() const
        {
            return impl_->rebalancer && impl_->rebalancer_on.load(std::memory_order_relaxed);
        }

        /**
         * @brief Reports the worker pool the scheduler built, after clamping.
         */
        WorkerPool SchedulerExecutionEngine::worker_pool() const
        {
            WorkerPool info;
            info.count      = impl_->scheduler.worker_count();
            info.first_core = impl_->scheduler.first_core();
            info.pinning    = impl_->scheduler.pinning();
            return info;
        }

        /**
         * @brief Zeroes the worker time and resets the event ledger before a run.
         */
        void SchedulerExecutionEngine::reset_profiling(Internal::Graph::CompiledGraph& graph, std::size_t expected_invocations)
        {
            impl_->scheduler.reset_worker_times();
            // Once per run, before any step's arm_for_execution() draws from it.
            impl_->scheduler.reset_dispatch_step();

            // reserve() folds in the last run's true per-row demand, so growth is outside the poller.
            graph.profiling_ledger.reserve(graph.profiling_multiplicities,
                                           static_cast<std::uint32_t>(expected_invocations),
                                           impl_->devices.count());
        }

        /**
         * @brief Reads the ledger into an observation.
         */
        void SchedulerExecutionEngine::collect_profiling(Internal::Graph::CompiledGraph& graph,
                                                         RunObservation& observation) const
        {
            SR_ZONE_FINE(impl_->context.profile_collector(), "run.collect");
            fill_observation(graph, observation);
            graph.part_records = impl_->scheduler.take_part_records();
        }

        /**
         * @brief Writes the workers' time of the run as values and starts their buckets again.
         */
        void SchedulerExecutionEngine::write_run_values() const
        {
            double busy_ms = 0.0;
            double stealing_ms = 0.0;
            double polling_ms = 0.0;
            double idle_ms = 0.0;
            const std::size_t workers = impl_->scheduler.worker_count();
            for (std::size_t i = 0; i < workers; ++i)
            {
                const auto split = impl_->scheduler.worker_times(static_cast<int>(i));
                busy_ms     += split.busy_ns / 1.0e6;
                stealing_ms += split.stealing_ns / 1.0e6;
                polling_ms  += split.polling_ns / 1.0e6;
                idle_ms     += split.idle_ns / 1.0e6;
            }
            impl_->scheduler.reset_worker_times();
            Profile::Collector& collector = impl_->context.profile_collector();
            SR_VALUE(collector, "worker.busy", "ms", busy_ms);
            SR_VALUE(collector, "worker.stealing", "ms", stealing_ms);
            SR_VALUE(collector, "worker.polling", "ms", polling_ms);
            SR_VALUE(collector, "worker.idle", "ms", idle_ms);
        }

        /**
         * @brief Retrieves the current execution metrics.
         *
         * Aggregates completed task and steal counts across all workers.
         *
         * @return ExecutionMetrics A structure containing the execution statistics.
         */
        ExecutionMetrics SchedulerExecutionEngine::metrics() const
        {
            ExecutionMetrics m;
            m.local_steals  = impl_->scheduler.local_steal_count();
            m.remote_steals = impl_->scheduler.remote_steal_count();
            const size_t workers = impl_->scheduler.worker_count();
            for (size_t i = 0; i < workers; ++i)
                m.tasks_completed += impl_->scheduler.completed_task_count(static_cast<int>(i));
            m.tasks_offloaded = static_cast<std::size_t>(impl_->scheduler.offloaded_task_count());
            m.tasks_funnelled = static_cast<std::size_t>(impl_->scheduler.funnelled_task_count());
            return m;
        }

        void SchedulerExecutionEngine::prepare(Internal::Graph::CompiledGraph& graph,
                                               const std::shared_ptr<const PlacementRules>& rules)
        {
            impl_->scheduler.prepare_offload(graph.all_nodes, rules);
        }

        /** @brief Forwards to the scheduler's set_offload_coordinator(). */
        void SchedulerExecutionEngine::install_offload(Internal::Graph::OffloadCoordinator* offload)
        {
            impl_->scheduler.set_offload_coordinator(offload);
        }

        Internal::Graph::OffloadSink& SchedulerExecutionEngine::offload_sink() noexcept
        {
            return impl_->scheduler;
        }

        void SchedulerExecutionEngine::install_part_kernels(const PartKernels* kernels) noexcept
        {
            impl_->scheduler.set_part_kernels(kernels);
        }

        /** @brief Forwards to the scheduler's set_remote_part_runner(). */
        void SchedulerExecutionEngine::install_remote_parts(Internal::Graph::RemotePartRunner* runner)
        {
            impl_->scheduler.set_remote_part_runner(runner);
        }

        /**
         * @brief Runs a compiled graph on the persistent worker pool and waits.
         */
        Result<void> SchedulerExecutionEngine::execute(Internal::Graph::CompiledGraph& graph)
        {
            // execute() is submit() then complete(), nothing more (modules/engine/execution/README.md).
            Result<void> submitted = submit(graph);
            if (!submitted)
                return submitted;
            return complete();
        }

        /**
         * @brief Starts a run on the worker pool without waiting for it (modules/engine/execution/README.md).
         * @pre No other run is in progress on this engine.
         */
        Result<void> SchedulerExecutionEngine::submit(Internal::Graph::CompiledGraph& graph)
        {
            SR_ZONE(impl_->context.profile_collector(), "run.submit");

            if (impl_->is_shutdown.load(std::memory_order_acquire))
                return make_error(Error{ErrorCode::InvalidState, "Execute called after shutdown."});
            if (graph.roots.empty())
                return make_error(Error{ErrorCode::InvalidGraph,
                                  "Received a compiled graph with no root nodes."});

            // An overlapping run is refused and leaves the owner's bit set (modules/engine/execution/README.md).
            if (!impl_->run_marker.try_begin_scheduled())
                return make_error(Error{ErrorCode::InvalidState,
                                  "ExecutionEngine::submit() is not reentrant: a graph run is "
                                  "already in progress on this engine."});

            // The guard clears the bit only on an early exit (modules/engine/execution/README.md).
            ScheduledRunRelease submit_guard(impl_->run_marker);
            impl_->sequence.clear();
            impl_->begin_run(false);

            // The first node may run once submitted, so the gate opens first; complete() closes it.
            if (impl_->device_gate != nullptr)
                impl_->device_gate->open();

            impl_->open_round(graph, false);

            // Handed off successfully: the run now owns the bit until complete().
            submit_guard.disarm();
            return {};
        }

        /**
         * @brief Starts the first step of a sequence; the scheduler's drain call starts the rest.
         * @see modules/engine/execution/README.md
         */
        Result<void> SchedulerExecutionEngine::submit_sequence(const std::vector<SequenceEntry>& entries)
        {
            SR_ZONE(impl_->context.profile_collector(), "run.submit_sequence");

            if (impl_->is_shutdown.load(std::memory_order_acquire))
                return make_error(Error{ErrorCode::InvalidState, "Execute called after shutdown."});
            Result<void> checked = RunSequence::check(entries);
            if (!checked)
                return checked;

            if (!impl_->run_marker.try_begin_scheduled())
                return make_error(Error{ErrorCode::InvalidState,
                                  "ExecutionEngine::submit_sequence() is not reentrant: a graph run "
                                  "is already in progress on this engine."});

            ScheduledRunRelease submit_guard(impl_->run_marker);
            impl_->sequence.begin(entries);
            impl_->sequence.prepare_step();
            impl_->sequence_done.reset();
            impl_->begin_run(true);
            impl_->scheduler.set_profiling_ledger(nullptr);

            if (impl_->device_gate != nullptr)
                impl_->device_gate->open();

            // The drain call of each step starts the next one.
            impl_->open_round(impl_->sequence.graph(), true);

            submit_guard.disarm();
            return {};
        }

        /**
         * @brief Starts a run and has its sentinel hand the observation over when the device work is done.
         */
        Result<void> SchedulerExecutionEngine::submit_observed(Internal::Graph::CompiledGraph& graph)
        {
            impl_->observe_on_completion.store(true, std::memory_order_release);
            Result<void> submitted = submit(graph);
            if (!submitted)
                impl_->observe_on_completion.store(false, std::memory_order_release);
            return submitted;
        }

        /**
         * @brief Waits for every step of the submitted run, drains the pool, releases the engine.
         *
         * The blocking half of a run. The flag is released whatever the run returns, so a
         * failed run leaves the engine usable.
         * @see modules/engine/execution/README.md
         */
        Result<void> SchedulerExecutionEngine::complete()
        {
            SR_ZONE(impl_->context.profile_collector(), "run.wait");

            const ScheduledRunRelease release_guard(impl_->run_marker);

            /** @brief Closes the gate submit() opened once the run's queues are drained. */
            struct GateClose
            {
                Internal::Memory::DeviceAccessGate* gate; /**< The gate to close; null for none. */

                /** @brief Closes the gate. */
                ~GateClose()
                {
                    if (gate != nullptr)
                        gate->close();
                }
            } const close_gate{impl_->device_gate};

            return impl_->close_round();
        }

        /**
         * @brief Whether the submitted run's last sentinel has already reported in.
         *
         * Note that this answers "has the DAG finished", not "is it safe to destroy
         * the plan" — the pool still has bookkeeping to drain, which complete()
         * waits for. For a sequence it answers whether its last step has started and ended.
         */
        bool SchedulerExecutionEngine::run_finished()
        {
            return impl_->sequence_submitted ? impl_->sequence_done.poll() : impl_->completion.poll();
        }

        /**
         * @brief Reports whether a scheduled or a chained run is in progress on this engine.
         */
        bool SchedulerExecutionEngine::run_in_progress() const noexcept
        {
            return impl_->run_marker.in_progress();
        }

        /** @brief Marks one chained run in progress. */
        void SchedulerExecutionEngine::begin_chained_run() noexcept
        {
            impl_->run_marker.begin_chained();
        }

        /** @brief Clears the mark one begin_chained_run() set. */
        void SchedulerExecutionEngine::end_chained_run() noexcept
        {
            impl_->run_marker.end_chained();
        }

        /** @brief Takes the idle-change bit only from an idle marker. */
        bool SchedulerExecutionEngine::begin_idle_change() noexcept
        {
            return impl_->run_marker.begin_idle_change();
        }

        /** @brief Clears the idle-change bit. */
        void SchedulerExecutionEngine::end_idle_change() noexcept
        {
            impl_->run_marker.end_idle_change();
        }

        /**
         * @brief Executes a compiled graph, taking ownership of it (modules/engine/execution/README.md).
         * @param graph The compiled graph to execute via move semantics.
         */
        Result<void> ExecutionEngine::execute(Internal::Graph::CompiledGraph&& graph)
        {
            Internal::Graph::CompiledGraph local = std::move(graph);
            return execute(local);
        }

    } // namespace Execution
} // namespace SushiRuntime
