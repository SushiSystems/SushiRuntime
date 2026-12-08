/**************************************************************************/
/* dispatch_executor.hpp                                                  */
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
 * @file dispatch_executor.hpp
 * @brief Declares DispatchExecutor, the worker's job queue and the thread that runs kernels.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <thread>

#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/interop/interop.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/distributed/worker_statistics.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/dispatch_executor/dispatch_job.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_plan.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_recorder.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_settler.hpp>
#include <SushiRuntime/dispatch_executor/held_tasks.hpp>
#include <SushiRuntime/dispatch_executor/worker_buffer_cache.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Holds the executor's bounds.
         */
        struct DispatchExecutorOptions
        {
            /** @brief Most jobs waiting to run; enqueue() then returns QueueFull. */
            std::size_t max_jobs = 1024;

            /** @brief Fails a task when no chunk of a requested input arrives for this long. */
            std::chrono::milliseconds pull_idle_timeout{5000};

            /** @brief Device whose context the cache's memory belongs to; see queue_for(). */
            std::size_t cache_device = 0;

            /** @brief Whether the runtime's devices have queues; false on a host runtime, which refuses every part. */
            bool has_device_queues = true;
        };

        /**
         * @brief Runs dispatched kernels as tasks of the worker's runtime, each on its device.
         *
         * The exec thread pins each job's buffers, pulls missing inputs and checks its device;
         * DispatchRecorder records and runs the batch, DispatchSettler reports each job.
         * @see modules/extension/dispatch_executor/README.md
         */
        class SUSHIRUNTIME_API DispatchExecutor final
        {
            public:
                /**
                 * @brief Builds an executor; no thread runs until start().
                 * @param kernels Not null; only read.
                 * @param cache Outlives the executor and every stream it sent.
                 * @param devices The runtime's queues, one per device; outlives the executor.
                 * @param graph An empty graph of the runtime that owns devices.
                 * @param interop The interop facade of that runtime.
                 */
                DispatchExecutor(sushi_ptr<KernelRegistry> kernels, WorkerBufferCache& cache,
                                 Transport& transport, Internal::Device::DeviceQueueSet& devices,
                                 Graph graph, Interop interop,
                                 const DispatchExecutorOptions& options);

                /** @brief Calls stop(). */
                ~DispatchExecutor();

                DispatchExecutor(const DispatchExecutor&) = delete;
                DispatchExecutor& operator=(const DispatchExecutor&) = delete;
                DispatchExecutor(DispatchExecutor&&) = delete;
                DispatchExecutor& operator=(DispatchExecutor&&) = delete;

                /** @brief Starts the exec thread; called once. */
                void start();

                /**
                 * @brief Gathers and runs one batch on the calling thread, as the exec thread would.
                 *
                 * A test that owns the cache and the transport calls it instead of waiting for
                 * the thread; a batch that needs an input from the master waits for it here too.
                 * @return False when no job waited or stop() began; nothing ran then.
                 */
                bool step();

                /**
                 * @brief Queues a dispatch the deduplicator has passed; called on the reader.
                 * @param from The connection the dispatch came on; every reply goes to it.
                 * @param chunk_bytes Data bytes per output chunk: MasterLink::chunk_bytes().
                 */
                [[nodiscard]] EnqueueStatus enqueue(PeerID from, Wire::TaskDispatchMessage dispatch,
                                                    std::uint32_t chunk_bytes);

                /** @brief Drops every queued job without a result; the master is gone. */
                void discard_queued() noexcept;

                /**
                 * @brief Refuses later jobs, sends a ShuttingDown result for each queued one,
                 *        lets the running batch finish and joins the thread.
                 */
                void stop() noexcept;

                /** @brief Returns the number of jobs waiting, for HEARTBEAT. */
                [[nodiscard]] std::uint32_t queue_depth() const noexcept;

                /**
                 * @brief Returns HEARTBEAT's oldest_held_task_id.
                 *
                 * A task is held from enqueue() until its TASK_RESULT frame has been handed to
                 * the transport's writer: pulled from its stream, or queued as a control frame.
                 * @return The smallest held id; with none held, the largest id whose result
                 *         was handed over plus one, or 0 before the first.
                 */
                [[nodiscard]] std::uint64_t oldest_held_task_id() const;

                /** @brief Returns the task counters; cache and reconnect fields stay 0. */
                [[nodiscard]] WorkerStatistics statistics() const noexcept;

            private:
                /** @brief Holds the jobs of one run and the pins they keep. */
                class Batch;

                /** @brief Gathers and runs batches until stop(). */
                void run() noexcept;

                /** @brief Gathers the waiting jobs into one batch and runs it. */
                void run_one_batch();

                /**
                 * @brief Takes the next job for a batch.
                 * @return None when the queue is empty, stop() began, or the next job reads a
                 *         buffer the batch writes; that job then opens the next batch.
                 */
                [[nodiscard]] std::optional<DispatchJob> next_job(const Batch& batch);

                /**
                 * @brief Pins a job's buffers and adds it to the batch with its task, or fails
                 *        the job.
                 * @param job Moved from once it joins the batch.
                 */
                void prepare(DispatchJob& job, Batch& batch);

                /** @brief Runs the recorded batch and settles each of its jobs. */
                void run_batch(Batch& batch);

                /** @brief Gets one input from the cache, pulling it from the master on a miss. */
                [[nodiscard]] CacheStatus acquire_input(const DispatchJob& job,
                                                        const BufferHandle& handle,
                                                        BufferView& view);

                /** @brief Logs that the cache has no room for a buffer of a task. */
                void log_no_room(std::uint64_t task_id, const BufferHandle& handle,
                                 const char* consequence) const;

                /**
                 * @brief Asks judge_job() about a job: its kernel, its device and the context.
                 * @param kernel_known Whether the registry has the job's operation.
                 */
                [[nodiscard]] JobVerdict verdict_of(const DispatchJob& job, bool kernel_known);

                /// @brief Guards jobs_, stopping_ and pulling_.
                mutable std::mutex mutex_;

                /// @brief Wakes the exec thread on a job and on stop().
                std::condition_variable ready_;

                /// @brief The kernels this worker can run.
                sushi_ptr<KernelRegistry> kernels_;

                /// @brief Supplies and pins the buffers of each job.
                WorkerBufferCache& cache_;

                /// @brief Carries requests, output streams and results.
                Transport& transport_;

                /// @brief The queue of each device, read to check a job's device.
                Internal::Device::DeviceQueueSet& devices_;

                /// @brief The queue bound and the pull timeout.
                DispatchExecutorOptions options_;

                /// @brief The exec thread.
                std::thread thread_;

                /// @brief Set by stop().
                bool stopping_ = false;

                /// @brief Jobs waiting, for queue_depth().
                std::atomic<std::uint32_t> queue_depth_{0};

                /// @brief Jobs waiting for the exec thread, oldest first.
                std::deque<DispatchJob> jobs_;

                /// @brief The input the exec thread is pulling; discard_queued() aborts it.
                std::optional<BufferHandle> pulling_;

                /// @brief The tasks held, shared with every output stream.
                std::shared_ptr<HeldTasks> held_;

                /// @brief Records each batch's tasks and runs them.
                DispatchRecorder recorder_;

                /// @brief Reports each job's outcome and counts it.
                DispatchSettler settler_;
        };

    } // namespace Distributed
} // namespace SushiRuntime
