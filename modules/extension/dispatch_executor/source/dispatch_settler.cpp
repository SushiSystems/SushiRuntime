/**************************************************************************/
/* dispatch_settler.cpp                                                   */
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
 * @file dispatch_settler.cpp
 * @brief Implements DispatchSettler and the output stream of a finished task.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#include <SushiRuntime/dispatch_executor/dispatch_settler.hpp>

#include <algorithm>
#include <cstddef>
#include <exception>
#include <utility>
#include <vector>

#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_executor_log_category.hpp>
#include <SushiRuntime/frame_transport/frame_sending.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /**
             * @brief Produces the output chunks of one finished task, then its TASK_RESULT.
             *
             * It sends the copy of each output its task took when its kernel ended, so a later
             * task that writes the same buffer cannot change what this one sends. Of each output it
             * sends the bytes of its runs, in run order: the whole buffer for a whole task, the
             * bytes the part wrote for a part.
             */
            class OutputStream final : public FrameSource
            {
                public:
                    /**
                     * @brief Builds the stream of a task whose kernel succeeded.
                     * @param outputs One copy per handle, of its size_bytes.
                     * @param runs One per handle: the bytes of it to send, inside its size.
                     */
                    OutputStream(std::shared_ptr<HeldTasks> held, std::uint64_t task_id,
                                 std::uint64_t generation, std::uint32_t chunk_bytes,
                                 std::vector<BufferHandle> handles,
                                 std::vector<std::vector<std::byte>> outputs,
                                 std::vector<ByteRuns> runs) noexcept
                        : held_(std::move(held)), task_id_(task_id), generation_(generation),
                          chunk_bytes_(chunk_bytes), handles_(std::move(handles)),
                          outputs_(std::move(outputs)), runs_(std::move(runs))
                    {

                    }

                    /** @brief Lets the task go if its result never left. */
                    ~OutputStream() override
                    {
                        if (!result_written_)
                            held_->let_go(task_id_, generation_);
                    }

                    OutputStream(const OutputStream&) = delete;
                    OutputStream& operator=(const OutputStream&) = delete;
                    OutputStream(OutputStream&&) = delete;
                    OutputStream& operator=(OutputStream&&) = delete;

                    [[nodiscard]] FrameSourceStatus next(OutboundFrame& frame) noexcept override
                    {
                        if (finished_)
                            return FrameSourceStatus::Finished;

                        const char* failure = nullptr;
                        try
                        {
                            frame.payload.clear();
                            skip_outputs_without_runs();
                            const Wire::CodecStatus status = output_ < handles_.size()
                                                                 ? write_chunk(frame)
                                                                 : write_result(frame);
                            if (status == Wire::CodecStatus::Ok)
                                return finished_ ? FrameSourceStatus::FinalFrame
                                                 : FrameSourceStatus::Frame;
                            failure = "a frame did not encode";
                        }
                        catch (const std::exception&)
                        {
                            failure = "an exception while encoding a frame";
                        }
                        catch (...)
                        {
                            failure = "an unknown exception while encoding a frame";
                        }

                        finished_ = true;
                        frame.payload.clear();
                        SR_LOG_ERROR(K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                                     "task {}: the output stream ended before its result: {}; the "
                                     "master takes the task back as a lost result",
                                     task_id_, failure);
                        return FrameSourceStatus::Finished;
                    }

                private:
                    /** @brief Moves past every output that has no byte to send: a part that wrote none of it. */
                    void skip_outputs_without_runs() noexcept
                    {
                        while (output_ < handles_.size() && runs_[output_].run_count == 0)
                            ++output_;
                    }

                    /** @brief Writes the next chunk of the current run and moves past it. */
                    [[nodiscard]] Wire::CodecStatus write_chunk(OutboundFrame& frame)
                    {
                        const BufferHandle& handle = handles_[output_];
                        const ByteRuns& runs = runs_[output_];
                        const std::uint64_t offset = runs.run_start(run_) + in_run_;
                        const std::uint64_t length =
                            std::min<std::uint64_t>(runs.run_length - in_run_, chunk_bytes_);

                        Wire::BufferChunkMessage chunk;
                        chunk.purpose = Wire::ChunkPurpose::TaskOutput;
                        chunk.task_id = task_id_;
                        chunk.handle = handle;
                        chunk.offset = offset;
                        if (length > 0)
                            chunk.data = SushiRuntime::span<const std::byte>(
                                outputs_[output_].data() + offset,
                                static_cast<std::size_t>(length));

                        frame.type = MessageType::BufferChunk;
                        frame.flags = 0;
                        in_run_ += length;
                        if (in_run_ == runs.run_length)
                        {
                            in_run_ = 0;
                            ++run_;
                        }
                        if (run_ == runs.run_count)
                        {
                            frame.flags = Wire::K_FRAME_FLAG_LAST_CHUNK;
                            ++output_;
                            run_ = 0;
                        }
                        return chunk.encode(frame.payload);
                    }

                    /** @brief Writes TASK_RESULT and lets the task go. */
                    [[nodiscard]] Wire::CodecStatus write_result(OutboundFrame& frame)
                    {
                        Wire::TaskResultMessage result;
                        result.task_id = task_id_;
                        result.status = Wire::TaskResultStatus::Succeeded;
                        result.outputs = handles_;

                        frame.type = MessageType::TaskResult;
                        frame.flags = 0;
                        const Wire::CodecStatus status = result.encode(frame.payload);
                        if (status != Wire::CodecStatus::Ok)
                            return status;

                        finished_ = true;
                        result_written_ = true;
                        held_->let_go(task_id_, generation_);
                        return status;
                    }

                    /// @brief Told when the result leaves.
                    std::shared_ptr<HeldTasks> held_;

                    /// @brief The task the outputs belong to.
                    std::uint64_t task_id_;

                    /// @brief The generation the task was held under.
                    std::uint64_t generation_;

                    /// @brief Data bytes per chunk.
                    std::uint32_t chunk_bytes_;

                    /// @brief The outputs, at the versions the dispatch named.
                    std::vector<BufferHandle> handles_;

                    /// @brief The bytes of each output, copied when its kernel ended.
                    std::vector<std::vector<std::byte>> outputs_;

                    /// @brief The bytes of each output to send.
                    std::vector<ByteRuns> runs_;

                    /// @brief The output being sent.
                    std::size_t output_ = 0;

                    /// @brief The run of that output being sent.
                    std::uint64_t run_ = 0;

                    /// @brief The next byte of that run, from its start.
                    std::uint64_t in_run_ = 0;

                    /// @brief Whether next() has nothing more to give.
                    bool finished_ = false;

                    /// @brief Whether TASK_RESULT was written into a frame.
                    bool result_written_ = false;
            };

            /** @brief Returns the bytes of each output to send: its whole size, or the runs its part wrote. */
            [[nodiscard]] std::vector<ByteRuns> runs_to_send(const Wire::TaskDispatchMessage& dispatch)
            {
                std::vector<ByteRuns> runs;
                runs.reserve(dispatch.outputs.size());
                for (std::size_t index = 0; index < dispatch.outputs.size(); ++index)
                {
                    if (dispatch.runs_whole())
                    {
                        const std::uint64_t size = dispatch.outputs[index].size_bytes;
                        runs.push_back(ByteRuns{0, size, size, 1});
                    }
                    else
                        runs.push_back(dispatch.part_outputs[index].runs);
                }
                return runs;
            }
        } // namespace

        DispatchSettler::DispatchSettler(WorkerBufferCache& cache, Transport& transport,
                                         std::shared_ptr<HeldTasks> held) noexcept
            : cache_(cache), transport_(transport), held_(std::move(held))
        {

        }

        void DispatchSettler::settle(DispatchEntry& entry, const std::string& run_failure)
        {
            const Wire::TaskDispatchMessage& dispatch = entry.job.dispatch;
            const std::uint64_t task_id = dispatch.task_id;

            if (!entry.ran)
            {
                // A kernel that threw may have written part of an output.
                for (const BufferHandle& handle : dispatch.outputs)
                    cache_.release(handle.id);
                const std::string& cause = !entry.failure.empty() ? entry.failure : run_failure;
                SR_LOG_ERROR(K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                             "task {}: the kernel of operation {} did not finish: {}; reported "
                             "as kernel failed",
                             task_id, dispatch.operation.value,
                             cause.empty() ? std::string("the run did not start the task") : cause);
                fail(entry.job.from, task_id, entry.job.generation,
                     Wire::TaskResultStatus::KernelFailed);
                return;
            }

            // A part wrote only its runs, so its copy is not a version of the buffer the cache may serve.
            for (const BufferHandle& handle : dispatch.outputs)
            {
                if (dispatch.runs_whole())
                    cache_.commit_output(handle);
                else
                    cache_.release(handle.id);
            }
            tasks_run_.fetch_add(1, std::memory_order_relaxed);

            std::unique_ptr<FrameSource> stream = std::make_unique<OutputStream>(
                held_, task_id, entry.job.generation, entry.job.chunk_bytes, dispatch.outputs,
                std::move(entry.copies), runs_to_send(dispatch));

            const SendStatus sent = transport_.send_stream(entry.job.from, std::move(stream));
            if (sent != SendStatus::Queued)
                SR_LOG_DEBUG(K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                             "task {}: the output stream to peer {} was not queued (status {})",
                             task_id, entry.job.from.value, static_cast<int>(sent));
        }

        WorkerStatistics DispatchSettler::statistics() const noexcept
        {
            WorkerStatistics statistics;
            statistics.tasks_run = tasks_run_.load(std::memory_order_relaxed);
            statistics.tasks_failed_kernel = failed_kernel_.load(std::memory_order_relaxed);
            statistics.tasks_failed_output_allocation =
                failed_output_allocation_.load(std::memory_order_relaxed);
            statistics.tasks_failed_input_unavailable =
                failed_input_unavailable_.load(std::memory_order_relaxed);
            statistics.tasks_failed_unknown_operation =
                failed_unknown_operation_.load(std::memory_order_relaxed);
            statistics.tasks_failed_shutting_down =
                failed_shutting_down_.load(std::memory_order_relaxed);
            statistics.tasks_failed_part_unsupported =
                failed_part_unsupported_.load(std::memory_order_relaxed);
            return statistics;
        }

        void DispatchSettler::count_failure(Wire::TaskResultStatus status) noexcept
        {
            switch (status)
            {
                case Wire::TaskResultStatus::Succeeded:
                    break;
                case Wire::TaskResultStatus::KernelFailed:
                    failed_kernel_.fetch_add(1, std::memory_order_relaxed);
                    break;
                case Wire::TaskResultStatus::OutputAllocationFailed:
                    failed_output_allocation_.fetch_add(1, std::memory_order_relaxed);
                    break;
                case Wire::TaskResultStatus::InputUnavailable:
                    failed_input_unavailable_.fetch_add(1, std::memory_order_relaxed);
                    break;
                case Wire::TaskResultStatus::UnknownOperation:
                    failed_unknown_operation_.fetch_add(1, std::memory_order_relaxed);
                    break;
                case Wire::TaskResultStatus::ShuttingDown:
                    failed_shutting_down_.fetch_add(1, std::memory_order_relaxed);
                    break;
                case Wire::TaskResultStatus::PartUnsupported:
                    failed_part_unsupported_.fetch_add(1, std::memory_order_relaxed);
                    break;
            }
        }

        void DispatchSettler::fail(PeerID from, std::uint64_t task_id, std::uint64_t generation,
                                    Wire::TaskResultStatus status)
        {
            count_failure(status);

            Wire::TaskResultMessage result;
            result.task_id = task_id;
            result.status = status;
            const SendStatus sent = send_message(transport_, from, result);
            held_->let_go(task_id, generation);
            if (sent != SendStatus::Queued)
                SR_LOG_DEBUG(K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                             "task {}: TASK_RESULT to peer {} was not queued (status {})", task_id,
                             from.value, static_cast<int>(sent));
        }

        void DispatchSettler::abandon(const DispatchJob& job, const char* cause) noexcept
        {
            try
            {
                SR_LOG_ERROR(K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                             "task {}: the worker failed outside the kernel: {}; reported as "
                             "kernel failed",
                             job.dispatch.task_id, cause);
                fail(job.from, job.dispatch.task_id, job.generation,
                     Wire::TaskResultStatus::KernelFailed);
            }
            catch (...)
            {
                held_->let_go(job.dispatch.task_id, job.generation);
                SR_LOG_ERROR(K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                             "the worker could not report a failed task; the master takes it "
                             "back as a lost result");
            }
        }

    } // namespace Distributed
} // namespace SushiRuntime
