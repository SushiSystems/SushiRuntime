/**************************************************************************/
/* offload_rig.hpp                                                        */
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
 * @file offload_rig.hpp
 * @brief Declares OffloadRig, which joins the bricks a node passes to a master with one worker.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/seeded_executor.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>
#include <SushiRuntime/cluster_load/cluster_statistics.hpp>
#include <SushiRuntime/cluster_load/in_memory_offload_policy.hpp>
#include <SushiRuntime/frame_transport/frame_sending.hpp>
#include <SushiRuntime/handle/device_key.hpp>
#include <SushiRuntime/in_process_transport/executor_drive.hpp>
#include <SushiRuntime/in_process_transport/in_process_transport.hpp>
#include <SushiRuntime/machine/node_facts.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>
#include <SushiRuntime/placement/placement_rules.hpp>
#include <SushiRuntime/task/in_memory_offload_sink.hpp>
#include <SushiRuntime/task/in_memory_placement_memory.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/task/task_types.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/recording_transport_events.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>

#include <SushiRuntime/offload_coordination/held_nodes.hpp>
#include <SushiRuntime/offload_coordination/local_completion.hpp>
#include <SushiRuntime/offload_coordination/node_return.hpp>
#include <SushiRuntime/offload_coordination/node_sender.hpp>
#include <SushiRuntime/offload_coordination/offload_dispatcher.hpp>
#include <SushiRuntime/offload_coordination/offload_marker.hpp>
#include <SushiRuntime/offload_coordination/producer_table.hpp>
#include <SushiRuntime/offload_coordination/rule_placement.hpp>
#include <SushiRuntime/offload_coordination/task_sender.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

#include "support/fake_instance_memory.hpp"
#include "support/handle_table.hpp"
#include "support/registered_worker.hpp"
#include "support/worker_wire.hpp"

/** @brief Holds the tests of the bricks a node passes on its way to a worker and back. */
namespace OffloadTests
{
    using namespace SushiRuntime;
    using namespace SushiRuntime::Distributed;
    using Internal::Graph::Node;

    /** @brief Asks a recorder for what it holds now, without waiting. */
    inline constexpr std::chrono::milliseconds K_NO_WAIT{0};

    /** @brief Holds the control frames a master endpoint queues per peer in most tests. */
    inline constexpr std::size_t K_QUEUE_FRAMES = 4096;

    /** @brief Holds the queue of a master endpoint that refuses every send. */
    inline constexpr std::size_t K_NO_QUEUE = 0;

    /** @brief Names the machine of the worker every test has. */
    inline constexpr const char* K_WORKER_NAME = "worker";

    /** @brief Names the machine of the worker connect_second_worker() adds. */
    inline constexpr const char* K_SECOND_WORKER_NAME = "second";

    /** @brief Names an operation the workers have a kernel for. */
    inline constexpr OperationID K_KNOWN_OPERATION{501};

    /** @brief Names an operation no worker has a kernel for. */
    inline constexpr OperationID K_ABSENT_OPERATION{502};

    /** @brief Names the one device of each worker. */
    inline constexpr DeviceKey K_WORKER_DEVICE{DeviceBackend::Host, HardwareIDKind::None, {}, 3};

    /** @brief Holds the elements of each buffer a test shares. */
    inline constexpr std::size_t K_BUFFER_ELEMENTS = 16;

    /** @brief Names the storage of one buffer of a test. */
    using Storage = std::array<float, K_BUFFER_ELEMENTS>;

    /** @brief Returns the bytes of a buffer's storage. */
    inline std::vector<std::byte> bytes_of(const Storage& storage)
    {
        const span<const std::byte> bytes(reinterpret_cast<const std::byte*>(storage.data()),
                                          sizeof(Storage));
        return {bytes.begin(), bytes.end()};
    }

    /**
     * @brief Joins every brick of the offload path to a threadless master endpoint, with one
     *        registered worker and two of its three buffers shared.
     *
     * The endpoints post their rounds to one SeededExecutor and read one ManualClock, so a frame
     * arrives only when a test steps the executor. No sink is bound: a test that sends a node back
     * binds sink_ first.
     */
    class OffloadRig : public ::testing::Test
    {
        protected:
            /** @brief Builds a master endpoint whose control queue holds @p queue_frames. */
            explicit OffloadRig(std::size_t queue_frames = K_QUEUE_FRAMES)
                : master_(InProcessTransport::make_master(fabric_, master_options(queue_frames),
                                                          make_drive()))
            {

            }

            /** @brief Registers the worker and shares first_ and second_. */
            void SetUp() override
            {
                ASSERT_TRUE(master_->start(master_events_).is_ok());
                worker_ = InProcessTransport::make_worker(fabric_, InProcessWorkerOptions(),
                                                          make_drive());
                worker_peer_ = open(*worker_, worker_events_);
                enrol(worker_peer_, K_WORKER_NAME);
                buffers_.share(handles_.place(first_.data()), sizeof(Storage));
                buffers_.share(handles_.place(second_.data()), sizeof(Storage));
            }

            /** @brief Stops the endpoints before the events they report to go. */
            void TearDown() override
            {
                if (second_worker_ != nullptr)
                    second_worker_->stop();
                if (worker_ != nullptr)
                    worker_->stop();
                master_->stop();
            }

            /** @brief Connects an endpoint that owes REGISTER; returns the master's id for it. */
            PeerID connect_stranger()
            {
                second_worker_ = InProcessTransport::make_worker(
                    fabric_, InProcessWorkerOptions(), make_drive());
                second_peer_ = open(*second_worker_, second_events_);
                directory_.add_peer(second_peer_, "test:stranger", steady_time(*clock_));
                return second_peer_;
            }

            /** @brief Connects and registers a second worker; returns the master's peer for it. */
            PeerID connect_second_worker()
            {
                second_worker_ = InProcessTransport::make_worker(
                    fabric_, InProcessWorkerOptions(), make_drive());
                second_peer_ = open(*second_worker_, second_events_);
                enrol(second_peer_, K_SECOND_WORKER_NAME);
                return second_peer_;
            }

            /** @brief Returns a node that reads @p read and writes @p written under @p op. */
            sushi_ptr<Node> fixed_node(OperationID op, void* read, void* written)
            {
                sushi_ptr<Node> node = make_sushi<Node>();
                node->metadata.op_id = op;
                node->io_reads_.emplace_back(handles_.place(read));
                node->io_writes_.emplace_back(handles_.place(written));
                return node;
            }

            /** @brief Returns a live list holding the handle of @p address @p count times. */
            std::shared_ptr<std::vector<GlobalHandle>> live_list(std::size_t count, void* address)
            {
                return std::make_shared<std::vector<GlobalHandle>>(count, handles_.place(address));
            }

            /** @brief Marks the given nodes under @p rules, as prepare() on the seam does. */
            void mark(const std::vector<sushi_ptr<Node>>& nodes,
                      const std::shared_ptr<const PlacementRules>& rules = nullptr)
            {
                marker_.mark(span<const sushi_ptr<Node>>(nodes.data(), nodes.size()), rules);
            }

            /**
             * @brief Returns the dispatches a worker received, once every frame the master sent to
             *        @p peer before this call has arrived.
             *
             * Control frames to one peer keep their order, so a PING queued after the dispatches
             * arrives after them.
             */
            std::vector<RecordedFrame> dispatches_at(PeerID peer, RecordingTransportEvents& events)
            {
                const std::size_t pings = events.frame_count(MessageType::Ping);
                EXPECT_EQ(send_message(*master_, peer, Wire::PingMessage()), SendStatus::Queued);
                executor_->run_all();
                EXPECT_TRUE(events.wait_for_frames(MessageType::Ping, pings + 1, K_NO_WAIT));
                return events.frames_of(MessageType::TaskDispatch);
            }

            /** @brief Returns the dispatches the first worker received. */
            std::vector<RecordedFrame> offered()
            {
                return dispatches_at(worker_peer_, worker_events_);
            }

            /** @brief Returns the dispatch at @p position the first worker received, decoded. */
            Wire::TaskDispatchMessage dispatch_at(std::size_t position)
            {
                return TestSupport::WorkerWire::decode<Wire::TaskDispatchMessage>(
                    offered().at(position));
            }

            /** @brief Takes every task out of the pending table, as a removal would. */
            std::vector<PendingTask> take_tasks()
            {
                std::vector<PendingTask> taken;
                pending_.drain(taken);
                return taken;
            }

            /** @brief Returns the version the shared buffers hold for the buffer at an address. */
            std::uint32_t version_of(void* address)
            {
                const std::optional<BufferHandle> handle =
                    buffers_.lookup(handles_.place(address));
                EXPECT_TRUE(handle.has_value());
                return handle.has_value() ? handle->version : 0;
            }

            /** @brief Returns the tasks the directory counts on the first worker. */
            std::uint32_t worker_inflight() const
            {
                std::vector<WorkerSnapshot> workers;
                directory_.snapshot(steady_time(*clock_), workers);
                EXPECT_FALSE(workers.empty());
                return workers.empty() ? 0 : workers.front().inflight;
            }

            /// @brief The storage of the first shared buffer.
            Storage first_{};

            /// @brief The storage of the second shared buffer.
            Storage second_{};

            /// @brief The storage of a buffer no test shares.
            Storage unshared_{};

        private:
            /** @brief Returns a drive over the test's executor and clock. */
            std::unique_ptr<TransportDrive> make_drive() const
            {
                return std::make_unique<ExecutorDrive>(executor_, clock_);
            }

            /** @brief Returns the options of a master endpoint with the given queue. */
            static InProcessMasterOptions master_options(std::size_t queue_frames)
            {
                InProcessMasterOptions options;
                options.control_queue_frames = queue_frames;
                return options;
            }

            /** @brief Starts a worker endpoint; returns the master's peer for it. */
            PeerID open(InProcessTransport& worker, RecordingTransportEvents& events)
            {
                EXPECT_TRUE(worker.start(events).is_ok());
                executor_->run_all();
                const std::vector<PeerID> connected = master_events_.connected();
                EXPECT_FALSE(connected.empty());
                return connected.empty() ? PeerID{} : connected.back();
            }

            /** @brief Registers a peer as a worker with one device, one kernel and eight slots. */
            void enrol(PeerID peer, const char* name)
            {
                Wire::WorkerRegistration registration;
                registration.build_id = "test-build";
                registration.facts.name = name;
                registration.facts.devices.emplace_back();
                registration.facts.devices.back().key = K_WORKER_DEVICE;
                registration.operations = {K_KNOWN_OPERATION};
                registration.max_jobs = 8;
                TestSupport::register_worker(directory_, peer, std::move(registration),
                                             steady_time(*clock_));
            }

        protected:
            /// @brief Runs the pump rounds of every endpoint on the stepping thread.
            std::shared_ptr<SeededExecutor> executor_ = std::make_shared<SeededExecutor>(5);

            /// @brief Times the endpoints and the bricks; no test advances it.
            std::shared_ptr<const Clock> clock_ = std::make_shared<ManualClock>();

            /// @brief The fabric the master and its workers share.
            InProcessFabric fabric_;

            /// @brief What the master endpoint reports; it outlives the endpoint.
            RecordingTransportEvents master_events_;

            /// @brief What the first worker endpoint receives; it outlives the endpoint.
            RecordingTransportEvents worker_events_;

            /// @brief What the second worker endpoint receives; it outlives the endpoint.
            RecordingTransportEvents second_events_;

            /// @brief The master endpoint the bricks send through.
            std::shared_ptr<InProcessTransport> master_;

            /// @brief The first worker endpoint, made by SetUp().
            std::shared_ptr<InProcessTransport> worker_;

            /// @brief The second worker endpoint, made by connect_second_worker().
            std::shared_ptr<InProcessTransport> second_worker_;

            /// @brief The master's name for the first worker's connection.
            PeerID worker_peer_;

            /// @brief The master's name for the second worker's connection.
            PeerID second_peer_;

            /// @brief Gives each buffer a handle that resolves to its address on device 0.
            TestSupport::HandleTable handles_;

            /// @brief Makes the copies of the shared buffers.
            TestSupport::FakeInstanceMemory memory_;

            /// @brief The shared buffers, on a master of two devices that share no SYCL context.
            SharedBuffers buffers_{handles_.resolver(), memory_, 2};

            /// @brief Moves the bytes of each task; every buffer of a test fits in one chunk.
            BufferExchange exchange_{buffers_, 4096};

            /// @brief Names the device of each buffer a test records.
            Internal::Graph::InMemoryPlacementMemory placement_{std::vector<std::size_t>{0, 1}};

            /// @brief The policy the dispatcher asks; it picks the first worker offered.
            std::shared_ptr<InMemoryOffloadPolicy> policy_ =
                std::make_shared<InMemoryOffloadPolicy>();

            /// @brief The directory with the test's workers.
            WorkerDirectory directory_;

            /// @brief The table that owns each node that is out.
            PendingTasks pending_;

            /// @brief The table that holds a node a rule makes wait.
            HeldNodes held_;

            /// @brief The table that records the producer of each version.
            ProducerTable producers_;

            /// @brief The sink a test binds when a node goes back or a run ends.
            Internal::Graph::InMemoryOffloadSink sink_;

            /// @brief The way back to the scheduler.
            NodeReturn returned_{buffers_, exchange_, directory_, held_};

            /// @brief Sends one task.
            TaskSender task_sender_{pending_, exchange_, *master_, *clock_};

            /// @brief Turns a node into a task.
            NodeSender node_sender_{buffers_, placement_, producers_, task_sender_};

            /// @brief Places a node by its rule, on a master named after no rule.
            RulePlacement rules_{directory_, held_,
                                 NodeFacts{"master", OperatingSystem::Unknown, {}, {}}};

            /// @brief Marks the nodes that may leave.
            OffloadMarker marker_{buffers_, directory_, rules_};

            /// @brief Records the writes of a node that ran here.
            LocalCompletion local_{buffers_, producers_};

            /// @brief Decides where each node goes.
            OffloadDispatcher dispatcher_{buffers_, directory_,   *policy_,  rules_,
                                          held_,    node_sender_, returned_, *clock_};
    };

    /** @brief Runs a test over a master endpoint whose control queue refuses every send. */
    class FullQueueRig : public OffloadRig
    {
        protected:
            /** @brief Builds the rig with a queue of no frames. */
            FullQueueRig() : OffloadRig(K_NO_QUEUE)
            {

            }
    };
} // namespace OffloadTests
