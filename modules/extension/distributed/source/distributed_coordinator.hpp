/**************************************************************************/
/* distributed_coordinator.hpp                                            */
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
 * @file distributed_coordinator.hpp
 * @brief Declares DistributedCoordinator, which composes the master's bricks behind the seam.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/handle/handle_resolver.hpp>
#include <SushiRuntime/machine/node_facts.hpp>
#include <SushiRuntime/memory/retire_observer.hpp>
#include <SushiRuntime/partition_session/linked_executor_source.hpp>
#include <SushiRuntime/task/remote_part_runner.hpp>
#include <SushiRuntime/task/offload_coordinator.hpp>
#include <SushiRuntime/task/task_types.hpp>
#include <SushiRuntime/distributed/cluster.hpp>
#include <SushiRuntime/cluster_load/cluster_statistics.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        class PlacementMemory;
    }

    namespace Distributed
    {
        /**
         * @brief Holds the coordinator's four counters since it was built and one gauge.
         */
        struct CoordinatorStatistics
        {
            std::uint64_t offloaded = 0;        /**< Tasks and parts queued to a worker. */
            std::uint64_t declined = 0;         /**< Offloadable dispatches left to run locally. */
            std::uint64_t redispatched = 0;     /**< Nodes taken back from a lost worker or task. */
            std::uint64_t stale_writebacks = 0; /**< Worker outputs dropped as out of date. */
            std::size_t alive_workers = 0;      /**< Workers registered and answering now. */
        };

        /**
         * @brief Implements the engine's OffloadCoordinator by wiring the master's bricks together.
         *
         * It builds the bricks of offload_coordination and the monitor, is the transport's only
         * event receiver, and routes each frame through a FrameRouter to the brick it is for. It
         * owns no mutex and holds no `switch` over message types; every lock belongs to a brick.
         */
        class SUSHIRUNTIME_API DistributedCoordinator final
            : public Internal::Graph::OffloadCoordinator,
              public Internal::Memory::RetireObserver
        {
            public:
                /**
                 * @brief Builds the bricks; nothing runs until start().
                 * @param buffers,memory Outlive the coordinator; Cluster::State owns all three.
                 * @param transport A master-side transport that was never started; not null.
                 * @param options Moved in; the secret stays here for the directory to read.
                 * @param session_id Names this master to its workers; drawn at random.
                 * @param master This machine's facts; copied.
                 */
                DistributedCoordinator(SharedBuffers& buffers,
                                       const Internal::Graph::PlacementMemory& memory,
                                       std::shared_ptr<Transport> transport,
                                       ClusterOptions options, std::uint64_t session_id,
                                       NodeFacts master);

                /** @brief Calls stop(), then destroys the bricks. */
                ~DistributedCoordinator() override;

                DistributedCoordinator(const DistributedCoordinator&) = delete;
                DistributedCoordinator& operator=(const DistributedCoordinator&) = delete;
                DistributedCoordinator(DistributedCoordinator&&) = delete;
                DistributedCoordinator& operator=(DistributedCoordinator&&) = delete;

                /**
                 * @brief Stores the sink that takes nodes back.
                 * @pre start() has not been called.
                 */
                void bind(Internal::Graph::OffloadSink& sink) override;

                /**
                 * @brief Starts the transport, then the monitor.
                 * @pre bind() was called.
                 * @return The transport's result; on a failure nothing is left running.
                 */
                [[nodiscard]] TransportResult start();

                /**
                 * @brief Ends all remote work; a second call does nothing.
                 *
                 * In order: close the pending table, the held table and the directory, so
                 * nothing more is dispatched or held; join the monitor; stop the transport,
                 * which joins every reader; drain the pending and the held tables and resubmit
                 * each node through the sink.
                 */
                void stop() noexcept override;

                /** @brief Forwards to OffloadMarker::mark() with the compile's rules. */
                void prepare(span<const sushi_ptr<Internal::Graph::Node>> nodes,
                             const std::shared_ptr<const PlacementRules>& rules) override;

                /**
                 * @brief Forwards to OffloadDispatcher::try_offload(); false once stopped. A
                 *        node held for its rule wakes the monitor for the end of the wait.
                 */
                [[nodiscard]] bool try_offload(Internal::Graph::Node& node) override;

                /** @brief Forwards to LocalCompletion::complete(). */
                void on_local_completion(Internal::Graph::Node& node) noexcept override;

                /** @brief Forwards to BufferSharing::share(). */
                void share(GlobalHandle handle, std::size_t bytes);

                /**
                 * @brief Returns the four counters and the alive worker count.
                 *
                 * Reads atomics of the bricks only; takes no lock.
                 */
                [[nodiscard]] CoordinatorStatistics statistics() const noexcept;

                /** @brief Forwards to BufferSharing::retire(). */
                void on_retire(GlobalHandle handle) noexcept override;

                /** @brief Returns every counter, the two gauges and one entry per worker. */
                [[nodiscard]] ClusterStatistics cluster_statistics() const;

                /** @brief Returns the alive workers' devices as executors a plan may cut onto. */
                [[nodiscard]] const Internal::Coherence::LinkedExecutorSource&
                linked_executors() const noexcept;

                /** @brief Returns the runner that sends a part to a worker's device. */
                [[nodiscard]] Internal::Graph::RemotePartRunner& part_runner() noexcept;

                /** @brief Reports whether an alive worker has a kernel for an operation. */
                [[nodiscard]] bool supports(OperationID op) const;

                /** @brief Forwards to WorkerDirectory::wait_for_workers(). */
                [[nodiscard]] bool wait_for_workers(std::size_t count,
                                                    std::chrono::milliseconds timeout);

                /** @brief Sets the liveness timeout the monitor applies and WELCOME carries. */
                void set_liveness_timeout(std::chrono::milliseconds timeout) noexcept;

                /** @brief Sets the task deadline the monitor applies; 0 sets no bound. */
                void set_task_deadline(std::chrono::milliseconds deadline) noexcept;

            private:
                struct Impl;

                /** @brief Holds the options, the transport and the bricks, in the order built. */
                std::unique_ptr<Impl> impl_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
