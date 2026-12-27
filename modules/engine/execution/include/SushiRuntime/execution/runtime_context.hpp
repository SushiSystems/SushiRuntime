/**************************************************************************/
/* runtime_context.hpp                                                    */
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
 * @file runtime_context.hpp
 * @brief Declares RuntimeContext, which builds the runtime's parts and owns the execution engine.
 * @author Mustafa Garip
 * @see modules/engine/execution/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>
#include <SushiRuntime/coherence/eviction_policy.hpp>
#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/common.hpp>
#include <SushiRuntime/core/executor.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/core/work_sharing.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/execution/run_observer_registry.hpp>
#include <SushiRuntime/execution/runs_in_flight.hpp>
#include <SushiRuntime/execution/runtime_settings.hpp>
#include <SushiRuntime/machine/device_kind.hpp>
#include <SushiRuntime/memory/borrowed_index.hpp>
#include <SushiRuntime/memory/coherence_horizon.hpp>
#include <SushiRuntime/memory/device_access_gate.hpp>
#include <SushiRuntime/memory/file_memory_space.hpp>
#include <SushiRuntime/memory/handle_ports.hpp>
#include <SushiRuntime/memory/memory_space.hpp>
#include <SushiRuntime/memory/usm_allocator.hpp>
#include <SushiRuntime/observability/transfer_counters.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/report/run_observer.hpp>
#include <SushiRuntime/topology/hw_discovery.hpp>
#include <SushiRuntime/topology/topology_provider.hpp>
#include <SushiRuntime/topology/topology_view.hpp>
#include <SushiRuntime/transfer/transfer_cost.hpp>
#include <SushiRuntime/report/transfer_observer.hpp>

namespace SushiRuntime
{
    class PlacementRules;
    struct NodeFacts;

    namespace Internal::Graph { class OffloadCoordinator; class OffloadSink; class RemotePartRunner; }
    class PartKernels;
    namespace Internal::Coherence { class TransferPath; class PartitionSessions; }

    namespace Internal::Execution
    {
        class ReplayCostSource;

        /**
         * @brief Builds the topology view, the device queues and the USM allocator, and owns
         *        the execution engine that runs on them.
         *
         * Created once per process and shared (via shared_ptr) between the fluent
         * API layer and all graphs it produces. Implemented with Pimpl.
         */
        class SUSHIRUNTIME_API RuntimeContext
        {
            public:
                /**
                 * @brief Holds the rules in force, whether a coordinator is installed, and the
                 *        generation both were published under; never changed once published.
                 * @see modules/engine/execution/README.md
                 */
                struct PlacementSnapshot
                {
                    std::shared_ptr<const PlacementRules> rules; /**< Null for none. */
                    std::uint64_t generation = 0;                /**< Changes before it. */
                    bool offload_installed = false;              /**< A coordinator is in. */
                };

                /**
                 * @brief Creates a runtime context and scans for hardware matching config.
                 * @param provider,distance_model Topology and NUMA distances; null selects the hwloc default.
                 * @param collector Takes the context's zones, values and counters; it must outlive the context.
                 * @return The context, or Unsupported when no device passes config or cannot be listed,
                 *         DeviceLost when a queue cannot be built, AllocationFailed when memory or a thread is refused.
                 * @see modules/engine/execution/README.md
                 */
                [[nodiscard]] static Result<std::shared_ptr<RuntimeContext>>
                create(const DeviceFilter& config = {},
                       std::shared_ptr<Internal::Topology::TopologyProvider> provider = nullptr,
                       std::shared_ptr<Internal::Topology::NUMADistanceModel> distance_model = nullptr,
                       const RuntimeSettings& settings = {},
                       Profile::Collector& collector = Profile::process_collector());

                /**
                 * @brief Builds a host context with no SYCL device or offload.
                 * @param device_count Host devices the context stands for; at least 1.
                 * @param executor,clock The executor that runs every node and the clock that times it; not null.
                 * @param provider,distance_model Topology and NUMA distances; null keeps the host's own.
                 * @param collector,device_kind Takes the zones, values and counters, outliving the context; the kind of every device.
                 * @param guard_device_memory Maps Device USM on guarded pages, as RuntimeSettings names it.
                 */
                [[nodiscard]] static Result<std::shared_ptr<RuntimeContext>>
                create_host(std::size_t device_count, std::shared_ptr<Executor> executor,
                            std::shared_ptr<const Clock> clock,
                            std::shared_ptr<Internal::Topology::TopologyProvider> provider = nullptr,
                            std::shared_ptr<const Internal::Topology::NUMADistanceModel> distance_model = nullptr,
                            Profile::Collector& collector = Profile::process_collector(),
                            DeviceKind device_kind = DeviceKind::CPU, bool guard_device_memory = false);

                /** @brief Stops the engine, then waits for every device queue. */
                ~RuntimeContext();

                /** @brief Copy and move are disabled to keep state integrity. */
                RuntimeContext(const RuntimeContext&) = delete;
                RuntimeContext& operator=(const RuntimeContext&) = delete;

                /**
                 * @brief Returns the runtime-wide settings this context was created with.
                 * @return A reference valid for this context's lifetime.
                 * @see modules/engine/execution/README.md
                 */
                const RuntimeSettings& settings() const noexcept;

                /**
                 * @brief Returns the collector this context records its zones, values and counters into.
                 * @return A reference valid for this context's lifetime.
                 */
                [[nodiscard]] Profile::Collector& profile_collector() const noexcept;

                /** @brief Returns the core-to-NUMA map and the NUMA distances. */
                [[nodiscard]] const Internal::Topology::TopologyView& topology() const noexcept;

                /** @brief Returns the device inventory and every SYCL queue built on it. */
                [[nodiscard]] Internal::Device::DeviceQueueSet& devices() noexcept;

                /**
                 * @brief Returns the replay costs a costed lane planner reads, probed once per device
                 *        the first time a plan on it asks.
                 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
                 */
                [[nodiscard]] ReplayCostSource& replay_costs() noexcept;

                /** @brief Returns the allocator that records and releases this context's USM. */
                [[nodiscard]] Internal::Memory::USMAllocator& memory() noexcept;

                /**
                 * @brief Returns the allocator as a shared handle, for an owner that may outlive
                 *        this context.
                 */
                [[nodiscard]] const std::shared_ptr<Internal::Memory::USMAllocator>& shared_memory() const noexcept;

                /**
                 * @brief Returns the gate that opens this context's Device USM to the host, or null
                 *        when the guard is off.
                 * @see modules/engine/execution/README.md
                 */
                [[nodiscard]] Internal::Memory::DeviceAccessGate* device_access_gate() const noexcept;

                /**
                 * @brief Returns the ports of this context's handle table, one per role.
                 *
                 * The API layer mints and retires through registry; readers take residency_reader and writers residency_writer.
                 * @return References valid for this context's lifetime.
                 * @see modules/engine/execution/README.md
                 */
                [[nodiscard]] Internal::Memory::HandlePorts handle_ports() noexcept;

                /**
                 * @brief Returns the memory spaces of the host and of each device, indexed by space id.
                 * @see modules/engine/task/include/SushiRuntime/task/handle_location.hpp
                 */
                [[nodiscard]] const std::vector<const Internal::Memory::MemorySpace*>& memory_spaces() const noexcept;

                /**
                 * @brief Returns the transfer paths the devices of this context support, in the order
                 *        they are tried; the context owns them.
                 */
                [[nodiscard]] const std::vector<Internal::Coherence::TransferPath*>& transfer_paths() const noexcept;

                /**
                 * @brief Returns the cost the coherence planners price copies with: the device
                 *        profile file's CostModel when one was loaded at create, the bytes otherwise.
                 * @see modules/engine/coherence/README.md
                 */
                [[nodiscard]] const Internal::Coherence::TransferCost& transfer_cost() const noexcept;

                /** @brief Returns the policy the coherence planners evict with; the context owns it. */
                [[nodiscard]] const Internal::Coherence::EvictionPolicy& eviction_policy() const noexcept;

                /**
                 * @brief Returns the registry that opens each graph's partition session and holds the profiles they share.
                 *
                 * It plans live when set_work_sharing() turned sharing on and it holds profiles.
                 * @see modules/engine/partition_session/README.md
                 */
                [[nodiscard]] Internal::Coherence::PartitionSessions& partitioning() noexcept;

                /**
                 * @brief Sets what a live partition minimises; Off runs every node whole.
                 *
                 * Turning sharing on with no profiles measures the devices with the runtime's probe kernels
                 * and seeds the profile store; a failed measurement is logged and leaves every node whole.
                 * @pre No graph of this runtime has recorded a run yet.
                 */
                void set_work_sharing(WorkSharing sharing);

                /**
                 * @brief Installs the observer every transfer path reports its copies to; null removes it.
                 * @param observer Co-owned while installed; a context starts with none.
                 * @pre No run is in flight.
                 */
                void install_transfer_observer(std::shared_ptr<SushiRuntime::TransferObserver> observer);

                /**
                 * @brief Adds the read-only memory space of a file range, under the lowest id a
                 *        removed file space left, and lets the file transfer path read it; called
                 *        between runs.
                 * @return The id of the space, InvalidArgument when the file cannot be read or is
                 *         shorter than the range, or AllocationFailed when no space id is left.
                 */
                [[nodiscard]] Result<MemorySpaceID> add_file_space(Internal::Memory::FileRange range);

                /**
                 * @brief Frees the file space with id and its id for the next add_file_space();
                 *        called between runs, once no live handle holds an instance there.
                 * @return Whether id named a file space; any other id is left alone.
                 */
                bool remove_file_space(MemorySpaceID id);

                /** @brief Returns the horizon the step drivers retire the coherence history at. */
                [[nodiscard]] Internal::Memory::CoherenceHorizon& coherence_horizon() noexcept;

                /**
                 * @brief Returns the runs in flight a debug build checks its host accesses
                 *        against; empty where K_LISTS_RUNS_IN_FLIGHT is false.
                 * @see modules/engine/execution/README.md
                 */
                [[nodiscard]] RunsInFlight& runs_in_flight() noexcept;

                /** @brief Returns the index that gives one Borrowed handle per range of caller-owned memory. */
                [[nodiscard]] Internal::Memory::BorrowedIndex& borrowed_handles() noexcept;

                /** @brief Returns the byte counters of explicit host and device transfers. */
                [[nodiscard]] Internal::Observability::TransferCounters& transfers() noexcept;

                /**
                 * @brief Returns the execution engine owned by this context.
                 *
                 * Separates thread orchestration from DAG construction: TaskGraph
                 * builds the plan; the engine drives it through the worker pool.
                 *
                 * @return ExecutionEngine& Reference to the active engine.
                 */
                ExecutionEngine& execution_engine();

                /**
                 * @brief Explicitly shuts down the execution engine and its worker pool.
                 *
                 * Calling this before the RuntimeContext destructor is optional but
                 * allows controlled, ordered teardown in sensitive environments.
                 * The destructor will call this automatically if not done explicitly.
                 */
                void shutdown();

                /**
                 * @brief Installs the coordinator that may run this context's nodes, co-owns it
                 *        and counts the change in placement().
                 * @pre No run is in flight, and every TaskGraph built with the coordinator being
                 *      replaced has been compiled, emptied by take_nodes() or destroyed.
                 * @param offload Null removes the installed one, and the only value a host context
                 *        takes; the context releases a share on the next install.
                 */
                void install_offload(std::shared_ptr<Internal::Graph::OffloadCoordinator> offload);

                /** @brief Returns the installed offload coordinator, or nullptr for none. */
                [[nodiscard]] Internal::Graph::OffloadCoordinator* offload() const noexcept;

                /**
                 * @brief Returns whether install_offload() takes a coordinator; a host context's
                 *        engine hands no node to one.
                 */
                [[nodiscard]] bool runs_offload() const noexcept;

                /**
                 * @brief Returns the sink an offload coordinator hands its nodes back to.
                 *
                 * A context whose engine runs no offload returns a sink that refuses every node.
                 * A coordinator may be bound to it and started before install_offload(), so a
                 * start that fails leaves the installed one in place.
                 */
                [[nodiscard]] Internal::Graph::OffloadSink& offload_sink();

                /**
                 * @brief Installs the part kernels the parts of a split node run through, and co-owns them.
                 * @pre No run is in flight.
                 * @param kernels Null removes the installed ones; a context starts with none, and a
                 *        split node then fails its run.
                 * @see modules/engine/execution/README.md
                 */
                void install_part_kernels(std::shared_ptr<const PartKernels> kernels);

                /** @brief Returns the installed part kernels, or nullptr for none. */
                [[nodiscard]] const PartKernels* part_kernels() const noexcept;

                /**
                 * @brief Installs the runner of the parts placed on workers' devices, and co-owns it.
                 * @pre No run is in flight.
                 * @param runner Null removes the installed one; a part placed on a worker is then refused.
                 * @see modules/engine/execution/README.md
                 */
                void install_remote_parts(std::shared_ptr<Internal::Graph::RemotePartRunner> runner);

                /**
                 * @brief Adds an observer that receives every finished run; a run is timed while one is added.
                 * @param observer Not null; the context co-owns it until it is removed.
                 * @param gate Whether it wants timing now; null for always. A closed gate skips its deliveries.
                 * @return The id remove_run_observer() takes.
                 * @see modules/engine/execution/README.md
                 */
                std::uint64_t add_run_observer(std::shared_ptr<RunObserver> observer,
                                               TimingGate gate = nullptr);

                /**
                 * @brief Removes the observer an add_run_observer() call returned @p id for.
                 *
                 * An id that is not added changes nothing.
                 */
                void remove_run_observer(std::uint64_t id) noexcept;

                /**
                 * @brief Returns whether a run armed now is timed: an ungated observer is added, a gate
                 *        is open, or a profile file is set and a plan was partitioned; any thread.
                 */
                [[nodiscard]] bool wants_device_timing() const noexcept;

                /** @brief Hands @p observation to every added observer, in the order they were added; any thread. */
                void notify_run(const RunObservation& observation) const noexcept;

                /**
                 * @brief Installs the placement rules the next compile reads and counts the change.
                 * @param rules Null removes the rules. A plan compiled earlier keeps its own share.
                 * @return False, changing nothing, when a run is in flight; a run that starts
                 *         meanwhile waits for the swap and then reads the new rules.
                 * @see modules/engine/execution/README.md
                 */
                [[nodiscard]] bool set_placement_rules(std::shared_ptr<const PlacementRules> rules);

                /**
                 * @brief Returns the record of the rules in force, whether a coordinator is
                 *        installed and their generation; never null, any thread.
                 *
                 * A compile reads it once; a plan compiled under another generation is stale.
                 * @see modules/engine/execution/README.md
                 */
                [[nodiscard]] std::shared_ptr<const PlacementSnapshot> placement() const noexcept;

                /**
                 * @brief Keeps the facts of the machine this context runs on.
                 * @pre Called at most once, before any graph of this context is compiled.
                 * @see modules/engine/execution/README.md
                 */
                void set_machine_facts(std::shared_ptr<const NodeFacts> facts);

                /** @brief Returns the facts of this machine, or null when none were set. */
                [[nodiscard]] const NodeFacts* machine_facts() const noexcept;

            private:
                struct Impl;

                /** @brief Takes the parts create() built; the engine is attached after it. */
                explicit RuntimeContext(sushi_ptr<Impl> impl) noexcept;

                /** @brief Pimpl handle for internal implementation details. */
                sushi_ptr<Impl> impl_;
        };

        /**
         * @brief Adds @p observer, behind @p gate when it has one, and returns the handle that removes it.
         *
         * The handle holds the context weakly, so a handle that outlives the context removes nothing.
         * @pre observer is not null.
         * @see modules/engine/execution/README.md
         */
        [[nodiscard]] SUSHIRUNTIME_API RunObserverHandle
        observe_runs(const std::shared_ptr<RuntimeContext>& context, std::shared_ptr<RunObserver> observer,
                     TimingGate gate = nullptr);

    } // namespace Execution
} // namespace SushiRuntime
