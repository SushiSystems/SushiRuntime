/**************************************************************************/
/* dispatch_recorder.hpp                                                  */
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
 * @file dispatch_recorder.hpp
 * @brief Declares DispatchRecorder, which records a batch's jobs as tasks and runs them.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/interop/interop.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/region/liveness.hpp>

#include <SushiRuntime/dispatch_executor/cache_lease.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_job.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Records each job of a batch as one task over borrowed views of its pinned
         *        buffers, on the device it names, and runs the batch as one graph.
         *
         * One run orders the jobs that share a buffer and overlaps the rest. Only the exec
         * thread calls it.
         * @see modules/extension/dispatch_executor/README.md
         */
        class SUSHIRUNTIME_API DispatchRecorder final
        {
            public:
                /** @brief Names what a job's task calls last, on the pool thread that ran its kernel. */
                using Ended = std::function<void(DispatchEntry&)>;

                /**
                 * @brief Builds a recorder over an empty graph of the worker's runtime.
                 * @param interop The interop facade of that runtime.
                 * @param ended Called once per task that ran, several at once; it does not throw.
                 */
                DispatchRecorder(Graph graph, Interop interop, Ended ended);

                DispatchRecorder(const DispatchRecorder&) = delete;
                DispatchRecorder& operator=(const DispatchRecorder&) = delete;
                DispatchRecorder(DispatchRecorder&&) = delete;
                DispatchRecorder& operator=(DispatchRecorder&&) = delete;

                /** @brief Drops the tasks of the batch before; called before the first record(). */
                void clear();

                /**
                 * @brief Records a job's task; a failure is kept in the entry.
                 * @param entry Must stay where it is until the next clear(): the task refers to it.
                 */
                void record(DispatchEntry& entry) noexcept;

                /**
                 * @brief Runs every task recorded since clear().
                 * @return Why the run failed, or empty when it ran or there was nothing to run.
                 */
                [[nodiscard]] std::string run();

            private:
                /**
                 * @brief Borrows the memory of each lease as a buffer and adds what Role makes of
                 *        it.
                 * @tparam Role Reads or Writes; its keys go to regions, its lives to lives.
                 * @return Nothing, or the runtime's refusal of a buffer.
                 */
                template <typename Role>
                [[nodiscard]] Result<void> add_buffers(const std::vector<CacheLease>& leases,
                                                       DeviceIndex device,
                                                       std::vector<BufferRegion>& regions,
                                                       std::vector<LivenessObserver>& lives);

                /// @brief Holds the tasks of the batch being run; cleared for each batch.
                Graph graph_;

                /// @brief Keeps the borrowed views of the batch, so each range keeps one handle.
                std::vector<Buffer<std::byte>> borrowed_;

                /// @brief Wraps the cache's memory as buffers the graph tracks.
                Interop interop_;

                /// @brief The owner every borrowed buffer names; the pins keep the memory.
                LivenessToken pinned_life_;

                /// @brief Told of each job whose kernel ended.
                Ended ended_;
        };

    } // namespace Distributed
} // namespace SushiRuntime
