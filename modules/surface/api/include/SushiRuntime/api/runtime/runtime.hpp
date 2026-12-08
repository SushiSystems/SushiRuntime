/**************************************************************************/
/* runtime.hpp                                                            */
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
 * @file runtime.hpp
 * @brief Declares Runtime, the entry point that builds a runtime and hands out its handles.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <SushiRuntime/context/context_handle.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/placement_class.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/version.hpp>
#include <SushiRuntime/handle/device_key.hpp>
#include <SushiRuntime/machine/node_facts.hpp>
#include <SushiRuntime/placement/placement_rules.hpp>
#include <SushiRuntime/report/partition_report.hpp>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/state.hpp>
#include <SushiRuntime/api/graph/dynamic_graph.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/interop/interop.hpp>
#include <SushiRuntime/api/runtime/advanced_controls.hpp>
#include <SushiRuntime/api/runtime/host_runtime_config.hpp>
#include <SushiRuntime/api/runtime/placement_scope.hpp>
#include <SushiRuntime/api/runtime/runtime_config.hpp>
#include <SushiRuntime/core/work_sharing.hpp>

namespace SushiRuntime
{
    class RunObserver;
    class RunObserverHandle;

    /**
     * @brief Builds a runtime and hands out the graphs, buffers and views that use it.
     *
     * The Runtime and every handle it hands out share ownership of one context, which is
     * destroyed with the last of them. A Runtime moves and does not copy; a moved-from
     * Runtime accepts assignment and destruction only.
     * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
     */
    class Runtime
    {
        public:
            /**
             * @brief Creates a runtime on the devices and with the settings of one struct.
             * @return The runtime, or an InvalidArgument, Unsupported, DeviceLost or
             *         AllocationFailed error.
             * @pre The loaded library is of the release of these headers; version_matches()
             *      tells.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] static Result<Runtime> create(const RuntimeConfig& config = {})
            {
                require_matching_version();
                Result<std::shared_ptr<NodeFacts>> facts = create_topology(config);
                if (!facts)
                    return make_error(std::move(facts.error()));
                Result<ContextHandle> context = create_context(config);
                if (!context)
                    return make_error(std::move(context.error()));
                Result<void> attached = attach_facts(*context, std::move(*facts));
                if (!attached)
                    return make_error(std::move(attached.error()));
                return Runtime(std::move(*context));
            }

            /**
             * @brief Creates a runtime that runs on the host: no device, no queue, no thread.
             *
             * Host nodes and launches over a count or an Extent run as jobs of the executor.
             * @return The runtime, or an InvalidArgument error for a bad label or no device.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] static Result<Runtime> create_host(const HostRuntimeConfig& config = {})
            {
                // The check is inline so it compares the caller's headers with the library.
                require_matching_version();
                return create_host_runtime(config);
            }

            Runtime(Runtime&&) noexcept = default;
            Runtime& operator=(Runtime&&) noexcept = default;
            Runtime(const Runtime&) = delete;
            Runtime& operator=(const Runtime&) = delete;
            ~Runtime() = default;

            /** @brief Returns a new, empty graph that runs on this runtime. */
            [[nodiscard]] Graph graph() const { return Graph(context_); }

            /**
             * @brief Returns a new, empty graph whose work is grouped into regions.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] DynamicGraph dynamic_graph() const
            {
                return DynamicGraph(context_);
            }

            /**
             * @brief Allocates a typed buffer of @p count elements on one device.
             * @param alignment Byte alignment of the address; 0 asks for the device default.
             * @return The buffer, or an AllocationFailed error when the device returns nothing.
             * @pre device names a device of this runtime, the byte size of count fits
             *      std::size_t, and alignment is 0 or a power of two.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            template <typename T>
            [[nodiscard]] Result<Buffer<T>> buffer(std::size_t count,
                                                   DeviceIndex device = DeviceIndex{0},
                                                   Residency residency = Residency::Shared,
                                                   std::size_t alignment = 0) const
            {
                return Buffer<T>::allocate("Runtime::buffer", context_, count, device, residency,
                                           alignment);
            }

            /**
             * @brief Makes a buffer of @p count elements that the runtime places, with no memory yet.
             * @param residency Residency::Planned; any other residency is refused.
             * @return The buffer, an InvalidArgument error for a residency other than Planned,
             *         or an AllocationFailed error when no handle is left.
             * @pre The byte size of count fits std::size_t.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            template <typename T>
            [[nodiscard]] Result<Buffer<T>> buffer(std::size_t count, Residency residency) const
            {
                if (residency != Residency::Planned)
                    return make_error(Detail::residency_needs_device("Runtime::buffer", residency));
                return Buffer<T>::plan("Runtime::buffer", context_, count);
            }

            /**
             * @brief Makes a Residency::Planned buffer of @p count elements whose one valid copy
             *        is the file at @p path from byte @p offset; the file must not change.
             * @return The buffer, an InvalidArgument error when the file cannot be read or is
             *         shorter than the range, or AllocationFailed when no handle or space is left.
             * @pre The byte size of count fits std::size_t.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            template <typename T>
            [[nodiscard]] Result<Buffer<T>> buffer_from_file(const std::string& path,
                                                             std::uint64_t offset,
                                                             std::size_t count) const
            {
                return Buffer<T>::plan_from_file("Runtime::buffer_from_file", context_, path,
                                                 offset, count);
            }

            /**
             * @brief Makes a double-buffered field of @p count elements that the runtime places.
             * @param residency Residency::Planned; any other residency is refused.
             * @return The state, an InvalidArgument error for a residency other than Planned,
             *         or an AllocationFailed error when no handle is left.
             * @pre The byte size of count fits std::size_t.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            template <typename T>
            [[nodiscard]] Result<State<T>> state(std::size_t count, Residency residency) const
            {
                if (residency != Residency::Planned)
                    return make_error(Detail::residency_needs_device("Runtime::state", residency));
                return State<T>::plan("Runtime::state", context_, count);
            }

            /**
             * @brief Allocates a double-buffered field of @p count elements on one device.
             * @param alignment Byte alignment of both fields; 0 asks for the device default.
             * @return The state, or an AllocationFailed error when the device returns nothing.
             * @pre device names a device of this runtime, the byte size of count fits
             *      std::size_t, and alignment is 0 or a power of two.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            template <typename T>
            [[nodiscard]] Result<State<T>> state(std::size_t count,
                                                 DeviceIndex device = DeviceIndex{0},
                                                 Residency residency = Residency::Shared,
                                                 std::size_t alignment = 0) const
            {
                return State<T>::allocate("Runtime::state", context_, count, device, residency,
                                          alignment);
            }

            /**
             * @brief Starts or stops the background thermal rebalancer.
             * @pre No run is in flight.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            SUSHIRUNTIME_API const Runtime& set_rebalancer_enabled(bool enabled) const;

            /**
             * @brief Blocks until every device queue of this runtime has finished its work.
             * @return Nothing, or a KernelFailed error when a queue reports a failed command.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API Result<void> wait() const;

            /** @brief Returns the view of this runtime's devices, queues and counters. */
            [[nodiscard]] AdvancedControls advanced() const noexcept
            {
                return AdvancedControls(context_);
            }

            /**
             * @brief Returns the facts of the machine this runtime runs on.
             * @return The facts built by create(), kept by the context; valid while this Runtime
             *         is not moved from.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API const NodeFacts& topology() const;

            /**
             * @brief Returns the key of a device: it names the same card in every run, whatever
             *        order the devices are listed in.
             * @pre device names a device of this runtime.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API DeviceKey device_key(DeviceIndex device) const;

            /**
             * @brief Returns the position of the device a key names in this run.
             * @return The index, or ErrorCode::InvalidArgument when no device holds the key.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API Result<DeviceIndex> device_index(const DeviceKey& key) const;

            /**
             * @brief Returns the scope that names a placement class and a key, bound to this
             *        runtime's rules and devices.
             * @param name Dotted name of the class, such as "sushiai.replica".
             * @param key  Key of the scope; 0 is a key like any other.
             * @pre name is not empty, does not start or end with '.' and holds no "..".
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API PlacementScope
            placement_scope(std::string_view name,
                            std::optional<std::uint64_t> key = std::nullopt) const;

            /**
             * @brief Returns the scope that names a class built elsewhere, such as "x"_class.
             * @param key Key of the scope; 0 is a key like any other.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] PlacementScope
            placement_scope(PlacementClass placement_class,
                            std::optional<std::uint64_t> key = std::nullopt) const noexcept
            {
                return PlacementScope(placement_class, key, context_);
            }

            /**
             * @brief Installs the rules that place the nodes of every graph of this runtime.
             *
             * A graph reads them at its next compile; a plan compiled earlier goes stale.
             * @return Nothing, or ErrorCode::InvalidState while a run of this runtime is in
             *         flight; wait for it and call again.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API Result<void>
            set_placement_rules(PlacementRules rules) const;

            /**
             * @brief Removes the placement rules, so the next compile of a graph places by none.
             * @return Nothing, or ErrorCode::InvalidState while a run of this runtime is in flight.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API Result<void> clear_placement_rules() const;

            /**
             * @brief Adds an observer that receives every finished run; the first add turns device timing on.
             * @param observer Not null; shared until the handle removes it. The caller includes
             *        <SushiRuntime/report/run_observer.hpp>.
             * @return The handle that removes it when destroyed or reset; it removes nothing after the runtime.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API RunObserverHandle
            add_run_observer(std::shared_ptr<RunObserver> observer) const;

            /**
             * @brief Returns the partition report of the graph that partitioned last, one row per device.
             *
             * Graph::partition_report() and DynamicGraph::partition_report() name the graph. The report
             * has no rows before a partition or once that graph is gone; the runtime README lists each row.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            [[nodiscard]] SUSHIRUNTIME_API PartitionReport partition_report() const;

            /**
             * @brief Sets whether the runtime shares work among its devices; Off, the default, runs every node whole.
             *
             * Time or Energy turns the partitioner on with or without a device profile file. With no file the
             * devices are measured by the runtime's probe kernels at the first call that turns sharing on.
             * @pre No graph of this runtime has run yet.
             * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
             */
            SUSHIRUNTIME_API void set_work_sharing(WorkSharing sharing);

            /** @brief Returns the sharing set_work_sharing() set last; Off before any call. */
            [[nodiscard]] SUSHIRUNTIME_API WorkSharing work_sharing() const;

            /** @brief Returns the facade that exchanges this runtime's memory with Vulkan. */
            [[nodiscard]] Interop interop() const noexcept { return Interop(context_); }

        private:
            // The library reads the handle of a runtime through this one seam.
            friend struct Detail::ContextHandleAccess;

            /**
             * @brief Builds the facts of the machine except its devices, and checks the labels.
             * @return The facts, or an InvalidArgument error naming the first label that breaks
             *         a rule, or an Unsupported error when the host name cannot be read.
             */
            [[nodiscard]] SUSHIRUNTIME_API static Result<std::shared_ptr<NodeFacts>>
            create_topology(const RuntimeConfig& config);

            /**
             * @brief Appends one DeviceFacts per device of a context to facts and hands the
             *        facts to the context, which every compile and scope reads them from.
             * @return Nothing, or an AllocationFailed error.
             */
            [[nodiscard]] SUSHIRUNTIME_API static Result<void>
            attach_facts(const ContextHandle& context, std::shared_ptr<NodeFacts> facts);

            /**
             * @brief Builds the context of a runtime on the devices and settings of a config.
             * @return The handle that shares the context, or why none was built.
             */
            [[nodiscard]] SUSHIRUNTIME_API static Result<ContextHandle>
            create_context(const RuntimeConfig& config);

            /**
             * @brief Builds a host runtime once its release is checked: a SeededExecutor of seed 0
             *        and a ManualClock at 0 stand in for an executor or a clock the config leaves null.
             */
            [[nodiscard]] SUSHIRUNTIME_API static Result<Runtime>
            create_host_runtime(const HostRuntimeConfig& config);

            /** @brief Builds the context of a host runtime; the config's executor and clock are set. */
            [[nodiscard]] SUSHIRUNTIME_API static Result<ContextHandle>
            create_host_context(const HostRuntimeConfig& config);

            /**
             * @brief Takes ownership of a built context that holds the facts of its machine.
             * @param context Must not be empty.
             */
            explicit Runtime(ContextHandle context) noexcept : context_(std::move(context))
            {
            }

            /** @brief The context shared with every handle; empty only after a move. */
            ContextHandle context_;
    };
} // namespace SushiRuntime
