/**************************************************************************/
/* dispatch_executor.cpp                                                  */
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
 * @file dispatch_executor.cpp
 * @brief Implements DispatchExecutor: the job queue, the exec thread and the batches.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#include <SushiRuntime/dispatch_executor/dispatch_executor.hpp>

#include <cstddef>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_executor_log_category.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_run.hpp>
#include <SushiRuntime/frame_transport/frame_sending.hpp>
#include <SushiRuntime/handle/memory_space_id.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/task/handle_location.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Holds the jobs of one run.
         *
         * Its entries never move, because the recorded tasks refer to them.
         */
        class DispatchExecutor::Batch final
        {
            public:
                /** @brief Adds a job whose buffers are pinned. */
                [[nodiscard]] DispatchEntry& add(DispatchJob job,
                                                 std::unique_ptr<const DispatchRun> run,
                                                 PinnedOperands operands)
                {
                    // A part leaves no version in the cache, so no later job reads what it writes.
                    if (job.dispatch.runs_whole())
                        for (const BufferHandle& output : job.dispatch.outputs)
                            written_.push_back(output.id);
                    return entries_.emplace_back(std::move(job), std::move(run),
                                                 std::move(operands));
                }

                /** @brief Takes no job from here on. */
                void close() noexcept
                {
                    closed_ = true;
                }

                /** @brief Returns whether the batch takes no more jobs. */
                [[nodiscard]] bool is_closed() const noexcept
                {
                    return closed_;
                }

                /** @brief Returns whether the batch holds no job. */
                [[nodiscard]] bool empty() const noexcept
                {
                    return entries_.empty();
                }

                /**
                 * @brief Returns the ids the whole tasks of the batch write, whose new versions the
                 *        cache keeps.
                 */
                [[nodiscard]] SushiRuntime::span<const GlobalHandle> written() const noexcept
                {
                    return SushiRuntime::span<const GlobalHandle>(written_.data(),
                                                                    written_.size());
                }

                /** @brief Returns the jobs, in the order they were added. */
                [[nodiscard]] std::deque<DispatchEntry>& entries() noexcept
                {
                    return entries_;
                }

            private:
                /// @brief One entry per job; a deque, so an entry stays where it was built.
                std::deque<DispatchEntry> entries_;

                /// @brief The ids the whole tasks of the batch write.
                std::vector<GlobalHandle> written_;

                /// @brief Whether close() was called.
                bool closed_ = false;
        };

        DispatchExecutor::DispatchExecutor(sushi_ptr<KernelRegistry> kernels,
                                           WorkerBufferCache& cache, Transport& transport,
                                           std::size_t device_count, Graph graph, Interop interop,
                                           const DispatchExecutorOptions& options)
            : kernels_(std::move(kernels)), transport_(transport), device_count_(device_count),
              options_(options), held_(std::make_shared<HeldTasks>()),
              pinner_(cache, transport, options.pull_idle_timeout),
              recorder_(std::move(graph), std::move(interop),
                        [this](DispatchEntry& entry)
                        {
                            settle(entry, std::string());
                        }),
              settler_(transport, held_)
        {

        }

        DispatchExecutor::~DispatchExecutor()
        {
            stop();
        }

        void DispatchExecutor::start()
        {
            thread_ = std::thread(&DispatchExecutor::run, this);
        }

        EnqueueStatus DispatchExecutor::enqueue(PeerID from, Wire::TaskDispatchMessage dispatch,
                                                std::uint32_t chunk_bytes)
        {
            const std::uint64_t task_id = dispatch.task_id;
            bool stopping = false;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                const EnqueueStatus admitted =
                    admit_dispatch(jobs_.size(), options_.max_jobs, stopping_);
                if (admitted == EnqueueStatus::QueueFull)
                    return admitted;

                stopping = admitted == EnqueueStatus::Stopping;
                if (!stopping)
                {
                    DispatchJob job;
                    job.from = from;
                    job.dispatch = std::move(dispatch);
                    job.chunk_bytes = usable_chunk_bytes(chunk_bytes);
                    job.generation = held_->hold(task_id);
                    jobs_.push_back(std::move(job));
                    queue_depth_.fetch_add(1, std::memory_order_relaxed);
                }
            }

            if (stopping)
            {
                settler_.fail(from, task_id, held_->hold(task_id),
                              Wire::TaskResultStatus::ShuttingDown);
                return EnqueueStatus::Stopping;
            }

            ready_.notify_one();

            Wire::TaskAcceptedMessage accepted;
            accepted.task_id = task_id;
            const SendStatus sent = send_message(transport_, from, accepted);
            if (sent != SendStatus::Queued)
                SR_LOG_DEBUG(K_DISPATCH_EXECUTOR_LOG_CATEGORY, "task {}: TASK_ACCEPTED to peer {} was not queued (status {})",
                             task_id, from.value, static_cast<int>(sent));
            return EnqueueStatus::Queued;
        }

        void DispatchExecutor::discard_queued() noexcept
        {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                jobs_.clear();
                queue_depth_.store(0, std::memory_order_relaxed);
                // Under the lock, so put_back() never queues a job of the connection that ended.
                held_->reset();
            }

            // No chunk can arrive any more; the abort ends the exec thread's wait at once.
            pinner_.abandon_pulls();
        }

        void DispatchExecutor::stop() noexcept
        {
            std::deque<DispatchJob> queued;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                stopping_ = true;
                queued.swap(jobs_);
                queue_depth_.store(0, std::memory_order_relaxed);
            }
            ready_.notify_all();

            try
            {
                for (const DispatchJob& job : queued)
                    settler_.fail(job.from, job.dispatch.task_id, job.generation,
                                  Wire::TaskResultStatus::ShuttingDown);
                if (!queued.empty())
                    SR_LOG_INFO(K_DISPATCH_EXECUTOR_LOG_CATEGORY, "worker stopping: {} queued tasks reported as shutting down",
                                queued.size());
            }
            catch (const std::exception& error)
            {
                SR_LOG_WARN(K_DISPATCH_EXECUTOR_LOG_CATEGORY, "worker stopping: not every queued task was reported: {}; the "
                            "master takes the rest back when the connection closes",
                            error.what());
            }
            catch (...)
            {
                SR_LOG_WARN(K_DISPATCH_EXECUTOR_LOG_CATEGORY, "worker stopping: not every queued task was reported: unknown "
                            "exception; the master takes the rest back when the connection "
                            "closes");
            }

            if (thread_.joinable())
                thread_.join();
        }

        std::uint32_t DispatchExecutor::queue_depth() const noexcept
        {
            return queue_depth_.load(std::memory_order_relaxed);
        }

        std::uint64_t DispatchExecutor::oldest_held_task_id() const
        {
            return held_->oldest();
        }

        WorkerStatistics DispatchExecutor::statistics() const noexcept
        {
            return settler_.statistics();
        }

        void DispatchExecutor::run() noexcept
        {
            for (;;)
            {
                {
                    std::unique_lock<std::mutex> lock(mutex_);
                    ready_.wait(lock, [this]
                                {
                                    return stopping_ || !jobs_.empty();
                                });
                    if (stopping_)
                        return;
                }

                run_one_batch();
            }
        }

        bool DispatchExecutor::step()
        {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                if (stopping_ || jobs_.empty())
                    return false;
            }

            run_one_batch();
            return true;
        }

        void DispatchExecutor::run_one_batch()
        {
            Batch batch;
            // The last batch's tasks hold &entry of a destroyed deque; this drops them unrun.
            recorder_.clear();
            while (std::optional<DispatchJob> job = next_job(batch))
            {
                try
                {
                    prepare(*job, batch);
                }
                catch (const std::exception& error)
                {
                    settler_.abandon(*job, error.what());
                }
                catch (...)
                {
                    settler_.abandon(*job, "unknown exception");
                }
            }

            if (!batch.empty())
                run_batch(batch);
        }

        std::optional<DispatchJob> DispatchExecutor::next_job(const Batch& batch)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (stopping_ || jobs_.empty() || batch.is_closed())
                return std::nullopt;

            // An input a job of this batch writes is in no cache yet; the next batch reads it.
            const std::vector<BufferHandle>& inputs = jobs_.front().dispatch.inputs;
            if (reads_a_written_buffer(
                    SushiRuntime::span<const BufferHandle>(inputs.data(), inputs.size()),
                    batch.written()))
                return std::nullopt;

            std::optional<DispatchJob> job(std::move(jobs_.front()));
            jobs_.pop_front();
            queue_depth_.fetch_sub(1, std::memory_order_relaxed);
            return job;
        }

        void DispatchExecutor::prepare(DispatchJob& job, Batch& batch)
        {
            const Wire::TaskDispatchMessage& dispatch = job.dispatch;
            if (const std::optional<Wire::TaskResultStatus> refusal = refusal_of(dispatch))
            {
                settler_.fail(job.from, dispatch.task_id, job.generation, *refusal);
                return;
            }

            // A part runs through the registry's part kernels, a whole task through its Kernel.
            const bool runs_whole = dispatch.runs_whole();
            const KernelRegistry::HostKernel* const host_kernel =
                runs_whole ? kernels_->find_host(dispatch.operation) : nullptr;
            const MemorySpaceID space =
                host_kernel != nullptr
                    ? Internal::Graph::host_memory_space()
                    : Internal::Graph::device_memory_space(dispatch.device_index);

            Result<PinnedOperands, PinFailure> pinned = pinner_.pin(job, space);
            if (!pinned)
            {
                const PinFailure& failure = pinned.error();
                // The batch gives its memory back once it ran, and the job is then tried alone.
                if (failure.cause == CacheStatus::AllocationFailed && !batch.empty())
                {
                    batch.close();
                    put_back(job);
                    return;
                }
                pinner_.log_failure(job, space, failure);
                settler_.fail(job.from, dispatch.task_id, job.generation, failure.report);
                return;
            }

            std::unique_ptr<const DispatchRun> run =
                runs_whole ? make_whole_task_run(kernels_->find(dispatch.operation))
                           : make_part_run(kernels_.get());
            DispatchEntry& entry =
                batch.add(std::move(job), std::move(run), std::move(pinned).value());
            entry.host_kernel = host_kernel;
            recorder_.record(entry);
        }

        void DispatchExecutor::put_back(DispatchJob& job)
        {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                if (!held_->is_held(job.dispatch.task_id, job.generation))
                    return;
                if (!stopping_)
                {
                    jobs_.push_front(std::move(job));
                    queue_depth_.fetch_add(1, std::memory_order_relaxed);
                    return;
                }
            }
            settler_.fail(job.from, job.dispatch.task_id, job.generation,
                          Wire::TaskResultStatus::ShuttingDown);
        }

        std::optional<Wire::TaskResultStatus>
        DispatchExecutor::refusal_of(const Wire::TaskDispatchMessage& dispatch) const
        {
            const std::uint64_t task_id = dispatch.task_id;
            const bool runs_whole = dispatch.runs_whole();
            const bool kernel_known = runs_whole ? kernels_->find(dispatch.operation) != nullptr
                                                 : kernels_->has_part_kernel(dispatch.operation);
            const JobVerdict verdict =
                judge_job(kernel_known, dispatch.device_index, device_count_);

            if (verdict == JobVerdict::UnknownOperation && !runs_whole)
            {
                SR_LOG_WARN(
                    K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                    "task {}: this worker has no part kernel for operation {}; reported as part "
                    "unsupported",
                    task_id, dispatch.operation.value);
                return Wire::TaskResultStatus::PartUnsupported;
            }

            if (verdict == JobVerdict::UnknownOperation)
            {
                SR_LOG_WARN(
                    K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                    "task {}: this worker has no kernel for operation {}; reported as unknown "
                    "operation",
                    task_id, dispatch.operation.value);
                return Wire::TaskResultStatus::UnknownOperation;
            }

            if (!runs_whole && !options_.has_device_queues)
            {
                SR_LOG_WARN(
                    K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                    "task {}: a part runs only on a queue, and this worker's runtime has none; "
                    "reported as part unsupported",
                    task_id);
                return Wire::TaskResultStatus::PartUnsupported;
            }

            if (!runs_whole && dispatch.part_first >= dispatch.part_last)
            {
                SR_LOG_WARN(K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                            "task {}: the part [{}, {}) is empty or reversed; reported as kernel failed",
                            task_id, dispatch.part_first, dispatch.part_last);
                return Wire::TaskResultStatus::KernelFailed;
            }

            if (verdict == JobVerdict::DeviceMissing)
            {
                SR_LOG_WARN(
                    K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                    "task {}: the dispatch names device {}, and this worker has {}; reported as "
                    "kernel failed",
                    task_id, dispatch.device_index, device_count_);
                return Wire::TaskResultStatus::KernelFailed;
            }
            return std::nullopt;
        }

        void DispatchExecutor::run_batch(Batch& batch)
        {
            std::string run_failure;
            try
            {
                run_failure = recorder_.run();
            }
            catch (const std::exception& error)
            {
                run_failure = error.what();
            }
            catch (...)
            {
                run_failure = "unknown exception";
            }

            for (DispatchEntry& entry : batch.entries())
                if (!entry.settled)
                    settle(entry, run_failure);
        }

        void DispatchExecutor::settle(DispatchEntry& entry, const std::string& run_failure) noexcept
        {
            entry.settled = true;
            try
            {
                settler_.settle(entry, run_failure);
            }
            catch (const std::exception& error)
            {
                settler_.abandon(entry.job, error.what());
            }
            catch (...)
            {
                settler_.abandon(entry.job, "unknown exception");
            }
        }

    } // namespace Distributed
} // namespace SushiRuntime
