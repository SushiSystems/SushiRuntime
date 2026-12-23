/**************************************************************************/
/* dispatch_job.hpp                                                       */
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
 * @file dispatch_job.hpp
 * @brief Declares DispatchJob, a queued dispatch, and DispatchEntry, a job of a batch.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/dispatch_executor/cache_lease.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_run.hpp>
#include <SushiRuntime/distributed/buffer_view.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Holds one dispatch that waits for the exec thread. */
        struct DispatchJob
        {
            /** @brief The connection every reply goes to. */
            PeerID from;

            /** @brief The task. */
            Wire::TaskDispatchMessage dispatch;

            /** @brief Data bytes per output chunk. */
            std::uint32_t chunk_bytes = 0;

            /** @brief What HeldTasks::hold() returned for the task. */
            std::uint64_t generation = 0;
        };

        /** @brief Holds one lease per buffer of a job, in the order its dispatch names them. */
        struct PinnedOperands
        {
            /** @brief Pins the inputs, each at the version the dispatch names. */
            std::vector<CacheLease> inputs;

            /** @brief Pins the outputs; the bytes of one the job does not read are unspecified. */
            std::vector<CacheLease> outputs;
        };

        /** @brief Holds the bytes of one output its task sends, taken when the kernel ended. */
        struct OutputCopy
        {
            /** @brief The bytes of the buffer to send: all of them, or the runs a part wrote. */
            ByteRuns runs;

            /**
             * @brief The buffer from the first run's start to the last run's end; null with no run.
             */
            std::unique_ptr<std::byte[]> bytes;
        };

        /**
         * @brief Holds one job of a batch from its leases to its outcome.
         *
         * Its task runs the kernel and settles the job on a pool thread while the batch runs; the
         * exec thread reads the entry only after the run returned.
         */
        struct DispatchEntry
        {
            /**
             * @brief Builds the entry of a job whose buffers are pinned.
             * @param form How the job submits on a queue: a whole task or a part; not null.
             * @param operands No lease in it is empty.
             */
            DispatchEntry(DispatchJob queued, std::unique_ptr<const DispatchRun> form,
                          PinnedOperands operands);

            /**
             * @brief Submits the job through its run form after the tasks before it, waits for it and copies
             *        each output; never throws.
             */
            void execute(sycl::queue& queue, const std::vector<sycl::event>& dependencies) noexcept;

            /**
             * @brief Runs the host kernel on the calling thread and copies each output; never
             *        throws.
             * @pre host_kernel is not null.
             */
            void execute_host() noexcept;

            /// @brief The dispatch and where its replies go.
            DispatchJob job;

            /// @brief How the job submits on a queue, chosen when the entry was built.
            std::unique_ptr<const DispatchRun> run;

            /// @brief The host form of the kernel; null when the operation has only a queue form.
            const KernelRegistry::HostKernel* host_kernel = nullptr;

            /// @brief Pins the memory of every buffer until the entry goes.
            PinnedOperands pinned;

            /// @brief The memory of each input, side by side as a kernel takes it.
            std::vector<BufferView> inputs;

            /// @brief The memory of each output, side by side as a kernel takes it.
            std::vector<BufferView> outputs;

            /// @brief What each output's stream sends, once the kernel ended.
            std::vector<OutputCopy> copies;

            /// @brief Why the task did not run to its end; empty when it did or never started.
            std::string failure;

            /// @brief Whether the kernel ran to its end and the outputs were copied.
            bool ran = false;

            /// @brief Whether the outcome was reported; the run never started the task of one that was not.
            bool settled = false;
        };

    } // namespace Distributed
} // namespace SushiRuntime
