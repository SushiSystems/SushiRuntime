/**************************************************************************/
/* distributed_coordinator.cpp                                            */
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
 * @file distributed_coordinator.cpp
 * @brief Implements DistributedCoordinator: the master's bricks wired behind the offload seam.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#include "distributed_coordinator.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <exception>
#include <string>
#include <utility>
#include <vector>

#include <SushiLog/text/text_format.hpp>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/cluster_load/offload_policy.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/wire/frame_router.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>
#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>
#include <SushiRuntime/offload_coordination/buffer_sharing.hpp>
#include <SushiRuntime/offload_coordination/held_nodes.hpp>
#include <SushiRuntime/offload_coordination/local_completion.hpp>
#include <SushiRuntime/offload_coordination/node_return.hpp>
#include <SushiRuntime/offload_coordination/node_sender.hpp>
#include <SushiRuntime/offload_coordination/offload_dispatcher.hpp>
#include <SushiRuntime/offload_coordination/offload_marker.hpp>
#include <SushiRuntime/offload_coordination/peer_departure.hpp>
#include <SushiRuntime/offload_coordination/producer_table.hpp>
#include <SushiRuntime/offload_coordination/refused_connections.hpp>
#include <SushiRuntime/offload_coordination/result_settler.hpp>
#include <SushiRuntime/offload_coordination/rule_placement.hpp>
#include <SushiRuntime/offload_coordination/task_sender.hpp>
#include <SushiRuntime/offload_coordination/transfer_frames.hpp>
#include <SushiRuntime/offload_coordination/worker_admission.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>
#include <SushiRuntime/offload_coordination/worker_executor_source.hpp>
#include <SushiRuntime/offload_coordination/worker_part_runner.hpp>
#include <SushiRuntime/cluster_monitor/cluster_monitor.hpp>
#include <SushiRuntime/cluster_monitor/ping_clock.hpp>

#include <SushiRuntime/distributed/distributed_log_category.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Names the endpoint of a transport whose start() reported none. */
            constexpr const char* K_UNNAMED_ENDPOINT = "an unnamed endpoint";

            /** @brief Bounds the wait in stop() for the peers to close after GOODBYE. */
            constexpr std::chrono::milliseconds K_FAREWELL_LIMIT{2000};

            /** @brief Returns the given policy, or LeastLoadedOffloadPolicy when it is null. */
            std::shared_ptr<OffloadPolicy> policy_or_default(
                std::shared_ptr<OffloadPolicy> policy)
            {
                if (policy)
                    return policy;
                return std::make_shared<LeastLoadedOffloadPolicy>();
            }

            /**
             * @brief Returns the transport after checking it is there.
             * @pre transport is not null.
             */
            std::shared_ptr<Transport> require_transport(std::shared_ptr<Transport> transport)
            {
                SR_VERIFY(transport != nullptr,
                          "DistributedCoordinator needs a master-side transport; got null.");
                return transport;
            }

            /** @brief Returns the monitor's timings out of the cluster's options. */
            ClusterMonitorOptions monitor_options(const ClusterOptions& options)
            {
                ClusterMonitorOptions timings;
                timings.liveness_timeout = options.liveness_timeout;
                timings.task_deadline = options.task_deadline;
                timings.registration_timeout = options.registration_timeout;
                return timings;
            }
        } // namespace

        /**
         * @brief Holds the master's bricks and the table from each message to the brick it is for.
         *
         * It is the transport's event receiver. Each frame is handled on the reader thread of the
         * peer that sent it, under the locks of the bricks alone.
         */
        struct DistributedCoordinator::Impl final : public TransportEvents
        {
            /** @brief Builds the bricks in the order they are declared and fills the routes. */
            Impl(SharedBuffers& shared_buffers, const Internal::Graph::PlacementMemory& memory,
                 std::shared_ptr<Transport> master_transport, ClusterOptions cluster_options,
                 std::uint64_t session_id, NodeFacts master)
                : options(std::move(cluster_options)),
                  buffers(shared_buffers),
                  transport(require_transport(std::move(master_transport))),
                  policy(policy_or_default(options.policy)),
                  refused(clock),
                  exchange(buffers, options.chunk_bytes),
                  sharing(buffers, producers, directory, *transport),
                  placement(directory, held, std::move(master)),
                  marker(buffers, directory, placement),
                  local(buffers, producers),
                  returned(buffers, exchange, directory, held),
                  task_sender(pending, exchange, *transport, clock),
                  node_sender(buffers, memory, producers, task_sender),
                  dispatcher(buffers, directory, *policy, placement, held, node_sender, returned,
                             clock),
                  part_runner(buffers, directory, task_sender, returned),
                  settler(pending, exchange, directory, producers, local, returned),
                  departure(directory, pending, producers, *transport, returned),
                  transfers(pending, directory, exchange, *transport, departure, clock),
                  monitor(directory, pending, held, returned, *transport, monitor_options(options),
                          clock),
                  admission(directory, *transport, returned, clock,
                            [this] { return session_terms(); }, session_id),
                  router([this](PeerID peer, const Wire::MalformedFrame& frame)
                         { refuse_malformed(peer, frame); })
            {
                build_routes();
            }

            /** @brief Fills the route table, one row per message a master takes. */
            void build_routes()
            {
                router.on<Wire::WorkerRegistration>(
                    [this](PeerID peer, std::uint8_t, Wire::WorkerRegistration& registration)
                    {
                        admission.admit(peer, std::move(registration));
                    });
                router.on<Wire::GoodbyeMessage>(
                    [this](PeerID peer, std::uint8_t, const Wire::GoodbyeMessage& goodbye)
                    {
                        departure.leave(peer, goodbye);
                    });
                router.on<Wire::TaskAcceptedMessage>(
                    [this](PeerID peer, std::uint8_t, const Wire::TaskAcceptedMessage& accepted)
                    {
                        pending.acknowledge(accepted.task_id, peer);
                    });
                router.on<Wire::TaskResultMessage>(
                    [this](PeerID peer, std::uint8_t, const Wire::TaskResultMessage& result)
                    {
                        settler.settle(peer, result);
                    });
                router.on<Wire::BufferRequestMessage>(
                    [this](PeerID peer, std::uint8_t, const Wire::BufferRequestMessage& request)
                    {
                        transfers.serve(peer, request);
                    });
                router.on<Wire::BufferChunkMessage>(
                    [this](PeerID peer, std::uint8_t flags, const Wire::BufferChunkMessage& chunk)
                    {
                        transfers.land(peer, chunk, (flags & Wire::K_FRAME_FLAG_LAST_CHUNK) != 0);
                    });
                router.on<Wire::BufferAbortMessage>(
                    [this](PeerID peer, std::uint8_t, const Wire::BufferAbortMessage& abort)
                    {
                        transfers.abandon(peer, abort);
                    });
                router.on<Wire::PongMessage>(
                    [this](PeerID peer, std::uint8_t, const Wire::PongMessage& pong)
                    {
                        directory.note_pong(peer, ping_round_trip_micros(clock, pong.token),
                                            pong.free_mem);
                    });
                router.on<Wire::HeartbeatMessage>(
                    [this](PeerID peer, std::uint8_t, const Wire::HeartbeatMessage& heartbeat)
                    {
                        directory.note_heartbeat(peer, heartbeat.queue_depth,
                                                 heartbeat.cache_bytes);
                        pending.note_heartbeat(peer, heartbeat.oldest_held_task_id);
                    });
            }

            /** @brief Expects a REGISTER from a new peer, or sends it away when the master stops. */
            void on_peer_connected(PeerID peer, const PeerDescription& info) override
            {
                admission.expect(peer, info.endpoint);
                departure.dismiss_if_leaving(peer);
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY,
                             "peer {} connected from {}; it owes REGISTER", peer.value,
                             info.endpoint);
            }

            /** @brief Refreshes the peer's liveness and routes a frame that is admitted. */
            void on_frame(PeerID peer, MessageType type, std::uint8_t flags,
                          SushiRuntime::span<const std::byte> payload) override
            {
                if (!admission.admits(peer, type))
                    return;

                directory.note_frame(peer, steady_time(clock));
                if (router.route(peer, type, flags, payload) == Wire::RouteStatus::Unhandled)
                    departure.drop(peer, SushiLog::format_text(
                                             "sent {}, which a master does not take",
                                             message_type_name(type)));
            }

            /** @brief Ends the session of a peer whose connection is gone. */
            void on_peer_lost(PeerID peer, const PeerLoss& loss) override
            {
                departure.lost(peer, loss);
            }

            /** @brief Counts and logs a connection that never became a peer. */
            void on_peer_refused(const PeerRefusal& refusal) override
            {
                refused.record(refusal);
            }

            /** @brief Records that a transport gave up connecting; a master's never does. */
            void on_connect_abandoned(const std::string& cause) override
            {
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY,
                             "a master-side transport reported an abandoned connect: {}", cause);
            }

            /** @brief Closes a peer whose frame does not decode. */
            void refuse_malformed(PeerID peer, const Wire::MalformedFrame& frame)
            {
                departure.drop_malformed(
                    peer, SushiLog::format_text("sent a malformed {} frame ({} bytes): decoding "
                                                "stopped at offset {} with status {}",
                                                message_type_name(frame.type), frame.length,
                                                frame.decoded.offset,
                                                static_cast<int>(frame.decoded.status)));
            }

            /** @brief Returns the timings in force, as WELCOME reports them. */
            [[nodiscard]] SessionTerms session_terms() const noexcept
            {
                SessionTerms terms;
                terms.liveness_timeout = monitor.liveness_timeout();
                terms.ping_interval = monitor.period();
                terms.chunk_bytes = options.chunk_bytes;
                return terms;
            }

            /// @brief The secret, the policy, the kernels kept alive and the timings.
            ClusterOptions options;

            /// @brief Names and versions of the shared buffers; owned by Cluster::State.
            SharedBuffers& buffers;

            /// @brief Carries every frame; this object is its only event receiver.
            std::shared_ptr<Transport> transport;

            /// @brief The clock every brick below reads.
            SteadyClock clock;

            /// @brief Names the worker of a node no rule places.
            std::shared_ptr<OffloadPolicy> policy;

            /// @brief The session, the liveness and the slots of each worker.
            WorkerDirectory directory;

            /// @brief The connections that never became a peer.
            RefusedConnections refused;

            /// @brief Lists the devices of the alive workers as executors a plan may cut parts onto.
            WorkerExecutorSource executors{directory, buffers};

            /// @brief The tasks out on a worker and the nodes they own.
            PendingTasks pending;

            /// @brief The nodes a rule holds until their worker registers or the bound passes.
            HeldNodes held;

            /// @brief The producer of each handle's current version and who holds it.
            ProducerTable producers;

            /// @brief Moves the bytes of each task out on a worker.
            BufferExchange exchange;

            /// @brief Shares the master's buffers and withdraws the retired ones.
            BufferSharing sharing;

            /// @brief Places a node by the rule that won for it.
            RulePlacement placement;

            /// @brief Marks the nodes of a compile that may leave.
            OffloadMarker marker;

            /// @brief Records what a node that ran here wrote.
            LocalCompletion local;

            /// @brief Gives each node back to the scheduler.
            NodeReturn returned;

            /// @brief Sends a task and enters it in the pending table.
            TaskSender task_sender;

            /// @brief Sends a whole node to a worker.
            NodeSender node_sender;

            /// @brief Decides where a marked node runs.
            OffloadDispatcher dispatcher;

            /// @brief Sends the parts a plan cut onto a worker's device.
            WorkerPartRunner part_runner;

            /// @brief Ends each task a worker answered.
            ResultSettler settler;

            /// @brief Ends the session of a peer that leaves.
            PeerDeparture departure;

            /// @brief Takes the frames that move buffer bytes.
            TransferFrames transfers;

            /// @brief The thread for pings, liveness and deadlines.
            ClusterMonitor monitor;

            /// @brief Takes each new connection to a registered worker.
            WorkerAdmission admission;

            /// @brief The handler of each message type a master takes.
            Wire::FrameRouter router;

            /// @brief Set by the first start().
            std::atomic<bool> started{false};

            /// @brief Set by the first stop().
            std::atomic<bool> stopped{false};

            /// @brief Set while the transport runs because this coordinator's start() started it.
            std::atomic<bool> owns_transport_run{false};
        };

        DistributedCoordinator::DistributedCoordinator(
            SharedBuffers& buffers, const Internal::Graph::PlacementMemory& memory,
            std::shared_ptr<Transport> transport, ClusterOptions options, std::uint64_t session_id,
            NodeFacts master)
            : impl_(std::make_unique<Impl>(buffers, memory, std::move(transport),
                                           std::move(options), session_id, std::move(master)))
        {

        }

        DistributedCoordinator::~DistributedCoordinator()
        {
            stop();
        }

        void DistributedCoordinator::bind(Internal::Graph::OffloadSink& sink)
        {
            impl_->returned.bind(sink);
        }

        TransportResult DistributedCoordinator::start()
        {
            Impl& impl = *impl_;
            TransportResult result;
            if (!impl.returned.is_bound())
            {
                result.status = TransportStatus::Failed;
                result.message = "the coordinator has no sink; bind() must run before start()";
                return result;
            }
            if (impl.started.exchange(true, std::memory_order_acq_rel))
            {
                result.status = TransportStatus::AlreadyStarted;
                result.message = "the coordinator was started before; a master starts once";
                return result;
            }

            result = impl.transport->start(impl);
            if (!result.is_ok())
                return result;
            impl.owns_transport_run.store(true, std::memory_order_release);

            std::string failure;
            try
            {
                impl.monitor.start();
            }
            catch (const std::exception& error)
            {
                failure = error.what();
            }
            catch (...)
            {
                failure = "unknown exception";
            }

            if (!failure.empty())
            {
                impl.owns_transport_run.store(false, std::memory_order_release);
                impl.transport->stop();
                result.status = TransportStatus::Failed;
                result.message = "cannot start the cluster monitor thread: " + failure;
                return result;
            }

            SR_LOG_INFO(K_DISTRIBUTED_LOG_CATEGORY,
                        "distributed master listening on {}, protocol v{}",
                        result.message.empty() ? K_UNNAMED_ENDPOINT : result.message.c_str(),
                        Wire::K_PROTOCOL_VERSION);
            return result;
        }

        void DistributedCoordinator::stop() noexcept
        {
            Impl& impl = *impl_;
            if (impl.stopped.exchange(true, std::memory_order_acq_rel))
                return;

            impl.pending.close();
            impl.held.close();
            impl.directory.close();
            impl.monitor.stop();

            // A transport another master started keeps running: it carries that master's peers.
            if (impl.owns_transport_run.exchange(false, std::memory_order_acq_rel))
            {
                impl.departure.dismiss_all(
                    std::min(K_FAREWELL_LIMIT, impl.monitor.liveness_timeout()));
                impl.transport->stop();
            }

            std::vector<PendingTask> tasks;
            std::vector<Internal::Graph::Node*> held;
            try
            {
                impl.pending.drain(tasks);
                impl.held.drain(held);
            }
            catch (const std::exception& error)
            {
                SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY,
                             "distributed master could not drain every pending task: {}; the "
                             "nodes not drained stay with the table and do not run",
                             error.what());
            }
            catch (...)
            {
                SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY,
                             "distributed master could not drain every pending task: unknown "
                             "exception; the nodes not drained stay with the table and do not "
                             "run");
            }

            // Every reader and the monitor are joined, so this thread alone holds the tasks.
            const std::size_t resubmitted = impl.returned.resubmit(
                SushiRuntime::span<PendingTask>(tasks.data(), tasks.size()));
            const std::size_t offered = impl.returned.offer(held);
            SR_LOG_INFO(K_DISTRIBUTED_LOG_CATEGORY,
                        "distributed master stopped; {} tasks returned to the scheduler",
                        resubmitted + offered);
        }

        void DistributedCoordinator::prepare(span<const sushi_ptr<Internal::Graph::Node>> nodes,
                                             const std::shared_ptr<const PlacementRules>& rules)
        {
            impl_->marker.mark(nodes, rules);
        }

        bool DistributedCoordinator::try_offload(Internal::Graph::Node& node)
        {
            Impl& impl = *impl_;
            if (!impl.dispatcher.try_offload(node))
                return false;

            impl.monitor.wake_by(std::min(impl.held.earliest(), impl.pending.earliest_deadline()));
            return true;
        }

        void DistributedCoordinator::on_local_completion(Internal::Graph::Node& node) noexcept
        {
            impl_->local.complete(node);
        }

        void DistributedCoordinator::share(GlobalHandle handle, std::size_t bytes)
        {
            impl_->sharing.share(handle, bytes);
        }

        CoordinatorStatistics DistributedCoordinator::statistics() const noexcept
        {
            const Impl& impl = *impl_;
            const OffloadDispatcherStatistics dispatched = impl.dispatcher.statistics();

            CoordinatorStatistics snapshot;
            snapshot.offloaded = dispatched.offloaded + impl.part_runner.sent();
            snapshot.declined = dispatched.declined;
            snapshot.redispatched = impl.returned.resubmitted();
            snapshot.stale_writebacks =
                impl.exchange.statistics().stale_writebacks + impl.transfers.fenced_chunks();
            snapshot.alive_workers = impl.directory.alive_count();
            return snapshot;
        }

        void DistributedCoordinator::on_retire(GlobalHandle handle) noexcept
        {
            impl_->sharing.retire(handle);
        }

        ClusterStatistics DistributedCoordinator::cluster_statistics() const
        {
            const Impl& impl = *impl_;
            const CoordinatorStatistics counted = statistics();
            const PeerDepartureStatistics departed = impl.departure.statistics();
            const RefusedConnectionStatistics refused = impl.refused.statistics();
            const ClusterMonitorStatistics monitored = impl.monitor.statistics();
            const BufferExchangeStatistics exchanged = impl.exchange.statistics();
            const TransportStatistics moved = impl.transport->statistics();

            ClusterStatistics snapshot;
            snapshot.offloaded = counted.offloaded;
            snapshot.declined = counted.declined;
            snapshot.redispatched = counted.redispatched;
            snapshot.stale_writebacks = counted.stale_writebacks;
            snapshot.alive_workers = counted.alive_workers;
            snapshot.handshake_rejected_auth = refused.wrong_proof;
            snapshot.handshake_rejected_version = refused.other_version;
            snapshot.peers_lost = departed.workers_lost;
            snapshot.peers_closed_malformed = departed.closed_malformed;
            snapshot.completed_remote = impl.settler.completed();
            snapshot.tasks_reaped_deadline = monitored.tasks_reaped_deadline;
            snapshot.tasks_reaped_unacknowledged = monitored.tasks_reaped_unacknowledged;
            snapshot.tasks_reaped_lost_result = monitored.tasks_reaped_lost_result;
            snapshot.bytes_sent = moved.bytes_sent;
            snapshot.bytes_received = moved.bytes_received;
            snapshot.chunks_sent = exchanged.chunks_sent;
            snapshot.chunks_received = exchanged.chunks_received;
            snapshot.transfers_aborted = exchanged.transfers_aborted;
            snapshot.send_queue_full = impl.task_sender.queue_full();
            snapshot.pending_tasks = impl.pending.size();
            snapshot.held_nodes = impl.held.size();
            impl.directory.snapshot(steady_time(impl.clock), snapshot.workers);
            return snapshot;
        }

        const Internal::Coherence::LinkedExecutorSource&
        DistributedCoordinator::linked_executors() const noexcept
        {
            return impl_->executors;
        }

        Internal::Graph::RemotePartRunner& DistributedCoordinator::part_runner() noexcept
        {
            return impl_->part_runner;
        }

        bool DistributedCoordinator::supports(OperationID op) const
        {
            return impl_->directory.supports(op);
        }

        bool DistributedCoordinator::wait_for_workers(std::size_t count,
                                                      std::chrono::milliseconds timeout)
        {
            return impl_->directory.wait_for_workers(count, timeout);
        }

        void DistributedCoordinator::set_liveness_timeout(
            std::chrono::milliseconds timeout) noexcept
        {
            impl_->monitor.set_liveness_timeout(timeout);
        }

        void DistributedCoordinator::set_task_deadline(std::chrono::milliseconds deadline) noexcept
        {
            impl_->monitor.set_task_deadline(deadline);
        }
    } // namespace Distributed
} // namespace SushiRuntime
