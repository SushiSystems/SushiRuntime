/**************************************************************************/
/* operand_pinner.cpp                                                     */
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
 * @file operand_pinner.cpp
 * @brief Implements OperandPinner: the order of the pins, the requests and the waits of one job.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#include <SushiRuntime/dispatch_executor/operand_pinner.hpp>

#include <cstddef>
#include <utility>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_executor_log_category.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_plan.hpp>
#include <SushiRuntime/frame_transport/frame_sending.hpp>
#include <SushiRuntime/log/logger.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns the words a log line uses for the way a pull ended. */
            const char* pull_end_name(CacheStatus status) noexcept
            {
                switch (status)
                {
                    case CacheStatus::TimedOut:
                        return "no chunk within the pull idle timeout";
                    case CacheStatus::Aborted:
                        return "transfer aborted";
                    case CacheStatus::Cancelled:
                        return "cache cleared for a new master session";
                    case CacheStatus::Ready:
                    case CacheStatus::NeedsPull:
                    case CacheStatus::PullOpen:
                    case CacheStatus::AllocationFailed:
                        break;
                }
                return "unknown";
            }

            /** @brief Returns the words a log line uses for what a task is reported as. */
            const char* report_name(Wire::TaskResultStatus report) noexcept
            {
                return report == Wire::TaskResultStatus::OutputAllocationFailed
                           ? "output allocation failed"
                           : "input unavailable";
            }

            /** @brief Returns whether a task reads the buffer an output names. */
            [[nodiscard]] bool reads(const Wire::TaskDispatchMessage& dispatch,
                                     const BufferHandle& output) noexcept
            {
                return reads_a_written_buffer(
                    SushiRuntime::span<const BufferHandle>(dispatch.inputs.data(),
                                                           dispatch.inputs.size()),
                    SushiRuntime::span<const GlobalHandle>(&output.id, 1));
            }
        } // namespace

        OperandPinner::OperandPinner(WorkerBufferCache& cache, Transport& transport,
                                     std::chrono::milliseconds pull_idle_timeout) noexcept
            : cache_(cache), transport_(transport), pull_idle_timeout_(pull_idle_timeout)
        {

        }

        Result<PinnedOperands, PinFailure> OperandPinner::pin(const DispatchJob& job,
                                                              MemorySpaceID space)
        {
            PinnedOperands pinned;
            pinned.inputs.resize(job.dispatch.inputs.size());
            pinned.outputs.resize(job.dispatch.outputs.size());

            // An output the job also reads comes after its input and so takes the input's memory.
            std::optional<PinFailure> failure = pin_outputs(job, space, false, pinned.outputs);
            if (!failure.has_value())
                failure = pin_inputs(job, space, pinned.inputs);
            if (!failure.has_value())
                failure = pin_outputs(job, space, true, pinned.outputs);
            if (failure.has_value())
                return make_error(std::move(*failure));
            return Result<PinnedOperands, PinFailure>(std::move(pinned));
        }

        void OperandPinner::log_failure(const DispatchJob& job, MemorySpaceID space,
                                        const PinFailure& failure) const
        {
            const std::uint64_t task_id = job.dispatch.task_id;
            const BufferHandle& buffer = failure.buffer;
            if (failure.cause == CacheStatus::AllocationFailed)
                SR_LOG_ERROR(
                    K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                    "task {}: cannot allocate {} bytes for buffer {} in memory space {} (budget "
                    "{}, in use {}); reported as {}",
                    task_id, buffer.size_bytes, buffer.id.to_low_word(), space.value(),
                    cache_.budget(), cache_.bytes(), report_name(failure.report));
            else
                SR_LOG_WARN(K_DISPATCH_EXECUTOR_LOG_CATEGORY,
                            "task {}: input buffer {} version {} did not arrive from peer {}: {}; "
                            "reported as {}",
                            task_id, buffer.id.to_low_word(), buffer.version, job.from.value,
                            pull_end_name(failure.cause), report_name(failure.report));
        }

        void OperandPinner::abandon_pulls()
        {
            cache_.abort_transfers();
        }

        std::optional<PinFailure> OperandPinner::pin_outputs(const DispatchJob& job,
                                                             MemorySpaceID space, bool also_read,
                                                             std::vector<CacheLease>& outputs)
        {
            const Wire::TaskDispatchMessage& dispatch = job.dispatch;
            for (std::size_t index = 0; index < outputs.size(); ++index)
            {
                const BufferHandle& handle = dispatch.outputs[index];
                if (reads(dispatch, handle) != also_read)
                    continue;
                const CacheStatus status = cache_.pin_output(handle, space, outputs[index]);
                if (status != CacheStatus::Ready)
                    return PinFailure{handle, status,
                                      Wire::TaskResultStatus::OutputAllocationFailed};
            }
            return std::nullopt;
        }

        std::optional<PinFailure> OperandPinner::pin_inputs(const DispatchJob& job,
                                                            MemorySpaceID space,
                                                            std::vector<CacheLease>& inputs)
        {
            const std::vector<BufferHandle>& handles = job.dispatch.inputs;
            for (std::size_t index = 0; index < handles.size(); ++index)
            {
                const CacheStatus status = cache_.begin_input(handles[index], space, inputs[index]);
                if (status == CacheStatus::NeedsPull)
                    request(job.from, handles[index]);
                if (status == CacheStatus::AllocationFailed)
                    return PinFailure{handles[index], status,
                                      Wire::TaskResultStatus::InputUnavailable};
            }

            for (std::size_t index = 0; index < handles.size(); ++index)
            {
                const CacheStatus status =
                    cache_.wait_input(space, pull_idle_timeout_, inputs[index]);
                if (status != CacheStatus::Ready)
                    return PinFailure{handles[index], status,
                                      Wire::TaskResultStatus::InputUnavailable};
            }
            return std::nullopt;
        }

        void OperandPinner::request(PeerID from, const BufferHandle& handle)
        {
            // A peer lost before this send refuses it; one lost after it reaches abandon_pulls().
            Wire::BufferRequestMessage message;
            message.id = handle.id;
            message.version = handle.version;
            if (send_message(transport_, from, message) != SendStatus::Queued)
                cache_.abort_transfer(handle.id, handle.version);
        }

    } // namespace Distributed
} // namespace SushiRuntime
