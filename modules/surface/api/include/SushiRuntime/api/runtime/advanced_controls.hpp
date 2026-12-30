/**************************************************************************/
/* advanced_controls.hpp                                                  */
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
 * @file advanced_controls.hpp
 * @brief Declares AdvancedControls, the read-only view of a runtime's devices and counters.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
 */

#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/device_index.hpp>
#include <SushiRuntime/machine/device_description.hpp>
#include <SushiRuntime/machine/part_kernels.hpp>

#include <SushiRuntime/api/runtime/runtime_config.hpp>
#include <SushiRuntime/context/context_handle.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/machine/worker_pool.hpp>
#include <SushiRuntime/report/transfer_observer.hpp>

namespace SushiRuntime
{
    class Runtime;

    namespace Internal::Graph
    {
        /// @brief Names the port that may run graph nodes elsewhere, in task/offload_coordinator.hpp.
        class OffloadCoordinator;
    } // namespace Internal::Graph

    /**
     * @brief Answers questions about a runtime's devices, workers and counters, and hands
     *        out the queue of a device.
     *
     * A view shares ownership of the runtime's context, so it answers after the Runtime
     * it came from is destroyed.
     * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
     */
    class AdvancedControls
    {
        public:
            /** @brief Returns how many devices the runtime drives; indices are [0, this). */
            [[nodiscard]] SUSHIRUNTIME_API std::size_t device_count() const;

            /**
             * @brief Returns the device inventory: GPUs and accelerators by key, then processors.
             * @return Entry i describes DeviceIndex{i}; valid while a handle of this
             *         runtime lives.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API const std::vector<DeviceDescription>& devices() const;

            /**
             * @brief Returns the queue the runtime submits a device's work on.
             * @return A reference valid while a handle of this runtime lives.
             * @pre device names a device of this runtime.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API sycl::queue& queue(DeviceIndex device) const;

            /**
             * @brief Returns the device whose work runs on queue, which may be any queue the
             *        runtime built for it: plain, in order or profiling.
             * @return Nothing when the runtime built no such queue.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API std::optional<DeviceIndex> device_of(const sycl::queue& queue) const;

            /** @brief Returns whether the background thermal rebalancer is running. */
            [[nodiscard]] SUSHIRUNTIME_API bool is_rebalancer_enabled() const;

            /**
             * @brief Returns the worker pool as built, which may differ from the request.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API WorkerPool worker_pool() const;

            /**
             * @brief Returns how many buffer handles of the runtime are live.
             * @return The handles the runtime's residency directory minted and has not retired:
             *         one per Buffer, two per State, one per borrowed range, and what its graphs
             *         and extensions hold.
             */
            [[nodiscard]] SUSHIRUNTIME_API std::size_t live_allocation_count() const;

            /**
             * @brief Returns the bytes explicit transfers copied host to device since startup.
             * @return A cumulative count; implicit shared-USM migration is not in it.
             */
            [[nodiscard]] SUSHIRUNTIME_API std::size_t host_to_device_bytes() const noexcept;

            /**
             * @brief Returns the bytes explicit transfers copied device to host since startup.
             * @return A cumulative count; implicit shared-USM migration is not in it.
             */
            [[nodiscard]] SUSHIRUNTIME_API std::size_t device_to_host_bytes() const noexcept;

            /**
             * @brief Installs the coordinator this runtime's runs offer their nodes to; null removes it.
             * @param coordinator Co-owned while installed; a runtime starts with none.
             * @pre No run of this runtime is in flight.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            SUSHIRUNTIME_API void
            install_offload(std::shared_ptr<Internal::Graph::OffloadCoordinator> coordinator) const;

            /**
             * @brief Installs the part kernels the parts of this runtime's split nodes run through; null removes them.
             * @param kernels Co-owned while installed; a runtime starts with none. An
             *        LocalPartKernels needs no network.
             * @pre No run of this runtime is in flight.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            SUSHIRUNTIME_API void
            install_part_kernels(std::shared_ptr<const PartKernels> kernels) const;

            /**
             * @brief Installs the observer every transfer path of this runtime reports its copies to; null removes it.
             * @param observer Co-owned while installed; a runtime starts with none. Called from the
             *        worker that runs a copy, so it must be safe to call from several threads.
             * @pre No run of this runtime is in flight.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            SUSHIRUNTIME_API void
            install_transfer_observer(std::shared_ptr<SushiRuntime::TransferObserver> observer) const;

            /**
             * @brief Makes the graph whose first problem opens the placement journal at journal_file place from it;
             *        the n-th graph with that first problem takes the n-th journal given, and other graphs plan as before.
             * @return InvalidArgument for a file that cannot be read, holds a malformed line or opens with no
             *         first partition; InvalidState when a graph with that first problem was already partitioned.
             * @pre No run of this runtime is in flight.
             * @see modules/engine/partition_session/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API Result<void> replay_placements(const std::string& journal_file) const;

        private:
            friend class Runtime;

            /**
             * @brief Shares ownership of a runtime's context.
             * @param context Must not be empty.
             */
            explicit AdvancedControls(ContextHandle context) noexcept
                : context_(std::move(context))
            {
            }

            /** @brief The runtime the answers are read from; never empty. */
            ContextHandle context_;
    };



} // namespace SushiRuntime
