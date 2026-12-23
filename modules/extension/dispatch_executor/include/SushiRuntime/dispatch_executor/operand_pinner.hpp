/**************************************************************************/
/* operand_pinner.hpp                                                     */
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
 * @file operand_pinner.hpp
 * @brief Declares OperandPinner, which gets the buffers of a job into the memory its kernel uses.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#pragma once

#include <chrono>
#include <optional>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/handle/memory_space_id.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/dispatch_executor/cache_lease.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_job.hpp>
#include <SushiRuntime/dispatch_executor/worker_buffer_cache.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Says which buffer of a job could not be pinned, and why. */
        struct PinFailure
        {
            /** @brief The buffer, as the dispatch names it. */
            BufferHandle buffer;

            /** @brief The cache's answer: AllocationFailed, TimedOut, Aborted or Cancelled. */
            CacheStatus cause = CacheStatus::AllocationFailed;

            /** @brief What the task is reported as when it is not tried again. */
            Wire::TaskResultStatus report = Wire::TaskResultStatus::InputUnavailable;
        };

        /**
         * @brief Pins the buffers of a job in one memory space, and pulls from the master what the
         *        worker does not hold.
         * @see modules/extension/dispatch_executor/README.md
         */
        class SUSHIRUNTIME_API OperandPinner final
        {
            public:
                /**
                 * @brief Builds a pinner; both references outlive it.
                 * @param pull_idle_timeout Ends a wait for an input when no chunk arrives for this
                 *        long; not positive waits without a limit.
                 */
                OperandPinner(WorkerBufferCache& cache, Transport& transport,
                              std::chrono::milliseconds pull_idle_timeout) noexcept;

                OperandPinner(const OperandPinner&) = delete;
                OperandPinner& operator=(const OperandPinner&) = delete;
                OperandPinner(OperandPinner&&) = delete;
                OperandPinner& operator=(OperandPinner&&) = delete;

                /**
                 * @brief Pins every buffer of a job in a space, waiting for the inputs it pulls.
                 *
                 * A buffer the job reads and writes has one address in both lists. The pulls of one
                 * job run together, and those still open when it fails go on without it.
                 * @return No empty lease, or the first buffer that could not be pinned.
                 */
                [[nodiscard]] Result<PinnedOperands, PinFailure> pin(const DispatchJob& job,
                                                                     MemorySpaceID space);

                /** @brief Logs why a job fails whose buffers pin() could not pin in a space. */
                void log_failure(const DispatchJob& job, MemorySpaceID space,
                                 const PinFailure& failure) const;

                /** @brief Ends every open pull, and with it a wait in pin(); the master is gone. */
                void abandon_pulls();

            private:
                /**
                 * @brief Pins the outputs a job also reads, or the ones it only writes.
                 * @param outputs One lease per output; the pinned ones are set.
                 * @return The output there is no room for, or nothing.
                 */
                [[nodiscard]] std::optional<PinFailure>
                pin_outputs(const DispatchJob& job, MemorySpaceID space, bool also_read,
                            std::vector<CacheLease>& outputs);

                /**
                 * @brief Asks for every input of a job, then waits for each.
                 * @param inputs One lease per input; every one is set on success.
                 * @return The input that did not arrive, or nothing.
                 */
                [[nodiscard]] std::optional<PinFailure> pin_inputs(const DispatchJob& job,
                                                                   MemorySpaceID space,
                                                                   std::vector<CacheLease>& inputs);

                /** @brief Sends BUFFER_REQUEST for a pull the cache opened, or ends the pull. */
                void request(PeerID from, const BufferHandle& handle);

                /// @brief Holds the buffers and assembles what is pulled.
                WorkerBufferCache& cache_;

                /// @brief Carries the requests.
                Transport& transport_;

                /// @brief The longest wait without a chunk.
                std::chrono::milliseconds pull_idle_timeout_;
        };

    } // namespace Distributed
} // namespace SushiRuntime
