/**************************************************************************/
/* worker_agent.cpp                                                       */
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
 * @file worker_agent.cpp
 * @brief Implements WorkerAgent: the four worker bricks composed over one transport.
 * @author Mustafa Garip
 */

#include <SushiRuntime/distributed/worker_agent.hpp>

#include <atomic>
#include <exception>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/coherence/usm_instance_allocator.hpp>
#include <SushiRuntime/memory/system_memory_probe.hpp>
#include <SushiRuntime/memory/usm_host_access.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/device_profile/cost_model.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/interop/interop.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/machine/node_facts.hpp>
#include <SushiRuntime/partition_session/partition_sessions.hpp>
#include <SushiRuntime/wire/frame_router.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>
#include <SushiRuntime/dispatch_deduplication/dispatch_deduplicator.hpp>
#include <SushiRuntime/dispatch_executor/cache_budget.hpp>
#include <SushiRuntime/dispatch_executor/dispatch_executor.hpp>
#include <SushiRuntime/dispatch_executor/worker_buffer_cache.hpp>
#include <SushiRuntime/master_link/master_connection.hpp>
#include <SushiRuntime/master_link/master_link.hpp>

#include <SushiRuntime/distributed/distributed_log_category.hpp>

#include "worker_identity.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Holds the device whose free memory the worker reports. */
            constexpr std::size_t K_REPORTED_DEVICE = 0;

            /** @brief Bounds the wait for the master's connection to drain in stop(). */
            constexpr std::chrono::milliseconds K_CLOSE_LIMIT{2000};

            /** @brief Returns the end the agent reports for the end of its link. */
            WorkerEnd worker_end_of(LinkEnd end) noexcept
            {
                switch (end)
                {
                    case LinkEnd::Running:
                        return WorkerEnd::Running;
                    case LinkEnd::Stopped:
                        return WorkerEnd::Stopped;
                    case LinkEnd::MasterUnreachable:
                        return WorkerEnd::MasterUnreachable;
                    case LinkEnd::RejectedAuthentication:
                        return WorkerEnd::RejectedAuthentication;
                    case LinkEnd::ProtocolMismatch:
                        return WorkerEnd::ProtocolMismatch;
                    case LinkEnd::MasterLost:
                        return WorkerEnd::MasterLost;
                    case LinkEnd::MasterLeft:
                        return WorkerEnd::MasterLeft;
                }
                return WorkerEnd::Running;
            }

            /**
             * @brief Returns the transport after checking it is there.
             * @pre transport is not null.
             */
            std::shared_ptr<Transport> require_transport(std::shared_ptr<Transport> transport)
            {
                SR_VERIFY(transport != nullptr,
                          "WorkerAgent needs a transport; a null one was passed");
                return transport;
            }

            /**
             * @brief Returns the registry after checking it is there.
             * @pre kernels is not null.
             */
            sushi_ptr<KernelRegistry> require_kernels(sushi_ptr<KernelRegistry> kernels)
            {
                SR_VERIFY(static_cast<bool>(kernels),
                          "WorkerAgent needs a kernel registry; a null one was passed");
                return kernels;
            }

            /** @brief Returns the registry sealed, so that no thread writes it from here on. */
            const KernelRegistry& sealed(KernelRegistry& kernels) noexcept
            {
                kernels.seal();
                return kernels;
            }

            /**
             * @brief Returns the budget of the worker's cache on the devices and the host of a
             *        runtime.
             * @param requested The bytes asked for in all; 0 for none.
             */
            CacheBudget cache_budget_of(Internal::Execution::RuntimeContext& context,
                                        std::uint64_t requested)
            {
                std::vector<std::uint64_t> device_memory;
                for (const DeviceDescription& device : context.devices().devices())
                {
                    if (device.memory_bytes == 0 && requested == 0)
                        SR_LOG_WARN(
                            K_DISTRIBUTED_LOG_CATEGORY,
                            "device {} reports no memory size; the worker's buffer cache takes {} "
                            "bytes on it",
                            device_memory.size(), K_UNSIZED_DEVICE_CACHE_BYTES);
                    device_memory.push_back(device.memory_bytes);
                }
                return plan_cache_budget(requested,
                                         SushiRuntime::span<const std::uint64_t>(
                                             device_memory.data(), device_memory.size()),
                                         Internal::Memory::SystemMemoryProbe().probe().total_bytes);
            }
        } // namespace

        /**
         * @brief Holds the worker's bricks and receives the transport's events for them.
         */
        struct WorkerAgent::Impl final : public TransportEvents
        {
            public:
                /**
                 * @brief Builds the bricks and the routing table; no thread runs yet.
                 * @param context Not null; shared, so it outlives the bricks built on it.
                 * @param topology The facts of the runtime's machine; REGISTER reports them.
                 * @param graph An empty graph of the runtime behind context.
                 * @param interop The interop facade of that runtime.
                 */
                Impl(std::shared_ptr<Internal::Execution::RuntimeContext> context,
                     const NodeFacts& topology, Graph graph, Interop interop,
                     std::shared_ptr<Transport> transport, sushi_ptr<KernelRegistry> kernels,
                     WorkerAgentOptions options);

                /** @brief Starts the exec thread, the heartbeat thread and the transport. */
                [[nodiscard]] TransportResult start();

                /** @brief Stops the bricks and the transport in the order the README gives. */
                void stop() noexcept;

                /** @brief Runs what the threads would: the link's due step, then one batch. */
                bool step();

                /** @brief Returns the link's end, waiting for it at most the timeout. */
                [[nodiscard]] WorkerEnd wait_for_end(std::chrono::milliseconds timeout);

                /** @brief Returns the counters of the executor, the cache and the link. */
                [[nodiscard]] WorkerStatistics statistics() const noexcept;

                /** @brief Records the connection and registers on it. */
                void on_peer_connected(PeerID peer, const PeerDescription& info) override;

                /** @brief Refreshes the master watch, then routes the frame to its brick. */
                void on_frame(PeerID peer, MessageType type, std::uint8_t flags,
                              SushiRuntime::span<const std::byte> payload) override;

                /** @brief Forgets the connection and acts on the link's answer. */
                void on_peer_lost(PeerID peer, const PeerLoss& loss) override;

                /** @brief Tells the link of a connection whose other end proved nothing. */
                void on_peer_refused(const PeerRefusal& refusal) override;

                /** @brief Ends the link. */
                void on_connect_abandoned(const std::string& cause) override;

            private:
                /** @brief Names how far the agent's life has come. */
                enum class Phase : std::uint8_t
                {
                    Built,   /**< start() has not been called. */
                    Started, /**< start() ran; stop() has work to do. */
                    Stopped, /**< stop() ran, or start() failed. */
                };

                /** @brief Returns the link's timing and how it probes this worker. */
                [[nodiscard]] MasterLinkOptions make_link_options();

                /** @brief Fills the routing table, one row per message a worker receives. */
                void build_routes();

                /** @brief Logs a frame that did not decode and closes its connection. */
                void refuse_malformed(PeerID peer, const Wire::MalformedFrame& frame);

                /** @brief Acts on the other bricks as a link change asks. */
                void apply(LinkChange change);

                /** @brief Queues a dispatch from the registered master unless it was seen. */
                void accept_dispatch(PeerID peer, Wire::TaskDispatchMessage& dispatch);

                /**
                 * @brief Closes the registered connection; waits until its queue drained when the
                 *        agent owns threads, and does not wait otherwise.
                 */
                void close_master() noexcept;

                /** @brief Writes the counters as one INFO line. */
                void log_statistics() const noexcept;

                /// @brief Supplies the queues kernels run on and the memory of the cache; first, so
                ///        last gone.
                std::shared_ptr<Internal::Execution::RuntimeContext> context_;

                /// @brief Carries every frame; the agent is its only receiver.
                std::shared_ptr<Transport> transport_;

                /// @brief The settings; owns the secret the transport borrows.
                WorkerAgentOptions options_;

                /// @brief The clock the cache and the link read.
                std::shared_ptr<const Clock> clock_;

                /// @brief The connection to the master that is open.
                MasterConnection connection_;

                /// @brief How far the agent's life has come.
                std::atomic<Phase> phase_{Phase::Built};

                /// @brief Makes the cache's memory: device memory for queues, host memory for host
                ///        kernels.
                Internal::Coherence::USMInstanceAllocator cache_memory_;

                /// @brief Copies bytes in and out of the cache's memory.
                Internal::Memory::USMHostAccess cache_access_;

                /// @brief The buffers of the tasks; destroyed after the transport stopped.
                WorkerBufferCache cache_;

                /// @brief The task ids seen in the master's session.
                DispatchDeduplicator deduplicator_;

                /// @brief What the link tells the master of this worker.
                const Wire::WorkerRegistration registration_;

                /// @brief The registration, the heartbeat and the master watch.
                MasterLink link_;

                /// @brief The job queue and the exec thread.
                DispatchExecutor executor_;

                /// @brief Maps each message type to the brick that owns it.
                Wire::FrameRouter router_;
        };

        WorkerAgent::Impl::Impl(std::shared_ptr<Internal::Execution::RuntimeContext> context,
                                const NodeFacts& topology, Graph graph, Interop interop,
                                std::shared_ptr<Transport> transport,
                                sushi_ptr<KernelRegistry> kernels, WorkerAgentOptions options)
            : context_(std::move(context)),
              transport_(require_transport(std::move(transport))),
              options_(std::move(options)),
              clock_(options_.clock != nullptr ? options_.clock : std::make_shared<SteadyClock>()),
              cache_memory_(context_->shared_memory()),
              cache_access_(context_->shared_memory()),
              cache_(cache_memory_, cache_access_,
                     cache_budget_of(*context_, options_.cache_bytes), *clock_),
              registration_(describe_worker(
                  options_, topology, context_->partitioning().profiles().model().get(),
                  sealed(*require_kernels(kernels)), cache_.budget())),
              link_(*transport_, registration_, make_link_options(), *clock_),
              executor_(kernels, cache_, *transport_, context_->devices().count(), std::move(graph),
                        std::move(interop),
                        DispatchExecutorOptions{options_.max_jobs, options_.pull_idle_timeout,
                                                context_->execution_engine().runs_queue_bodies()}),
              router_([this](PeerID peer, const Wire::MalformedFrame& frame)
                      { refuse_malformed(peer, frame); })
        {
            build_routes();
        }

        MasterLinkOptions WorkerAgent::Impl::make_link_options()
        {
            MasterLinkOptions link;
            link.heartbeat_interval = options_.heartbeat_interval;
            link.heartbeat_probe = [this]
            {
                Wire::HeartbeatMessage heartbeat;
                heartbeat.queue_depth = executor_.queue_depth();
                heartbeat.oldest_held_task_id = executor_.oldest_held_task_id();
                heartbeat.cache_bytes = cache_.bytes();
                return heartbeat;
            };
            link.free_memory_probe = [this]
            {
                return context_->devices().free_memory(K_REPORTED_DEVICE);
            };
            return link;
        }

        void WorkerAgent::Impl::build_routes()
        {
            router_.on<Wire::WelcomeMessage>(
                [this](PeerID peer, std::uint8_t, Wire::WelcomeMessage& welcome)
                {
                    apply(link_.on_welcome(peer, welcome));
                });
            router_.on<Wire::RejectMessage>(
                [this](PeerID peer, std::uint8_t, Wire::RejectMessage& reject)
                {
                    link_.on_reject(peer, reject);
                });
            router_.on<Wire::GoodbyeMessage>(
                [this](PeerID peer, std::uint8_t, Wire::GoodbyeMessage& goodbye)
                {
                    link_.on_goodbye(peer, goodbye);
                });
            router_.on<Wire::PingMessage>(
                [this](PeerID peer, std::uint8_t, Wire::PingMessage& ping)
                {
                    link_.on_ping(peer, ping);
                });
            router_.on<Wire::TaskDispatchMessage>(
                [this](PeerID peer, std::uint8_t, Wire::TaskDispatchMessage& dispatch)
                {
                    accept_dispatch(peer, dispatch);
                });
            router_.on<Wire::BufferChunkMessage>(
                [this](PeerID, std::uint8_t flags, Wire::BufferChunkMessage& chunk)
                {
                    if (chunk.purpose == Wire::ChunkPurpose::PullReply)
                        cache_.accept_chunk(chunk, (flags & Wire::K_FRAME_FLAG_LAST_CHUNK) != 0);
                });
            router_.on<Wire::BufferAbortMessage>(
                [this](PeerID, std::uint8_t, Wire::BufferAbortMessage& abort)
                {
                    cache_.abort_transfer(abort.id, abort.version);
                });
            router_.on<Wire::BufferReleaseMessage>(
                [this](PeerID, std::uint8_t, Wire::BufferReleaseMessage& release)
                {
                    cache_.release(release.id);
                });
        }

        void WorkerAgent::Impl::refuse_malformed(PeerID peer, const Wire::MalformedFrame& frame)
        {
            SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY,
                        "master {} sent a malformed {} frame ({} bytes): the field at offset {} "
                        "did not decode (codec status {}); closing the connection",
                        connection_.endpoint_of(peer), message_type_name(frame.type),
                        frame.length, frame.decoded.offset,
                        static_cast<int>(frame.decoded.status));
            transport_->close_peer(peer);
        }

        void WorkerAgent::Impl::apply(LinkChange change)
        {
            if (change == LinkChange::RegisteredNewSession)
            {
                cache_.clear();
                deduplicator_.clear();
                return;
            }

            if (change == LinkChange::Disconnected)
                executor_.discard_queued();
        }

        void WorkerAgent::Impl::accept_dispatch(PeerID peer,
                                                Wire::TaskDispatchMessage& dispatch)
        {
            const std::uint64_t task_id = dispatch.task_id;
            const std::optional<PeerID> master = link_.master();
            if (!master || *master != peer)
            {
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY,
                             "task {}: dispatched on peer {}, which is not registered; ignored",
                             task_id, peer.value);
                return;
            }

            if (!deduplicator_.mark_seen(task_id))
                return;

            const EnqueueStatus status =
                executor_.enqueue(peer, std::move(dispatch), link_.chunk_bytes());
            if (status == EnqueueStatus::QueueFull)
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY,
                             "task {}: the job queue holds {} tasks, its bound; nothing is sent "
                             "and the master takes the task back",
                             task_id, options_.max_jobs);
        }

        TransportResult WorkerAgent::Impl::start()
        {
            Phase expected = Phase::Built;
            if (!phase_.compare_exchange_strong(expected, Phase::Started))
                return TransportResult{TransportStatus::AlreadyStarted,
                                       "the worker agent was started before"};

            // A fact REGISTER cannot carry is refused before a thread runs or a peer is dialled.
            if (std::optional<std::string> problem = Wire::unsendable_fact(registration_))
            {
                phase_.store(Phase::Stopped);
                return TransportResult{TransportStatus::InvalidArgument, std::move(*problem)};
            }

            TransportResult result;
            try
            {
                if (options_.own_threads)
                {
                    executor_.start();
                    link_.start();
                }
                result = transport_->start(*this);
            }
            catch (const std::exception& error)
            {
                result = TransportResult{TransportStatus::Failed,
                                         std::string("the worker agent could not start: ") +
                                             error.what()};
            }

            if (!result.is_ok())
            {
                // The transport did not start for this agent, so it is not this agent's to stop.
                phase_.store(Phase::Stopped);
                executor_.stop();
                link_.stop();
            }
            return result;
        }

        void WorkerAgent::Impl::close_master() noexcept
        {
            try
            {
                const std::optional<PeerID> master = link_.master();
                if (!master)
                    return;

                transport_->close_peer(*master);

                if (!options_.own_threads)
                    return;

                if (!connection_.wait_until_closed(*master, K_CLOSE_LIMIT))
                    SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY,
                                "master {} did not take the worker's last frames within {} ms; "
                                "GOODBYE may be lost and the master then waits for its liveness "
                                "timeout",
                                connection_.endpoint_of(*master), K_CLOSE_LIMIT.count());
            }
            catch (const std::exception& error)
            {
                SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY,
                            "could not close the master's connection in order: {}; the "
                            "transport's stop closes it",
                            error.what());
            }
        }

        void WorkerAgent::Impl::log_statistics() const noexcept
        {
            try
            {
                const WorkerStatistics counters = statistics();
                SR_LOG_INFO(K_DISTRIBUTED_LOG_CATEGORY,
                            "worker stopped: {} tasks run; failed: {} kernel, {} output "
                            "allocation, {} input unavailable, {} unknown operation, {} shutting "
                            "down, {} part unsupported; cache {} bytes, {} evictions; "
                            "{} reconnects",
                            counters.tasks_run, counters.tasks_failed_kernel,
                            counters.tasks_failed_output_allocation,
                            counters.tasks_failed_input_unavailable,
                            counters.tasks_failed_unknown_operation,
                            counters.tasks_failed_shutting_down,
                            counters.tasks_failed_part_unsupported, counters.cache_bytes,
                            counters.cache_evictions, counters.reconnects);
            }
            catch (const std::exception& error)
            {
                SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY,
                            "could not log the worker's statistics: {}", error.what());
            }
        }

        void WorkerAgent::Impl::stop() noexcept
        {
            Phase expected = Phase::Started;
            if (!phase_.compare_exchange_strong(expected, Phase::Stopped))
            {
                expected = Phase::Built;
                (void)phase_.compare_exchange_strong(expected, Phase::Stopped);
                return;
            }

            executor_.stop();
            link_.say_goodbye();
            close_master();
            transport_->stop();
            link_.stop();
            log_statistics();
        }

        bool WorkerAgent::Impl::step()
        {
            link_.step();
            return executor_.step();
        }

        WorkerEnd WorkerAgent::Impl::wait_for_end(std::chrono::milliseconds timeout)
        {
            return worker_end_of(link_.wait_for_end(timeout));
        }

        WorkerStatistics WorkerAgent::Impl::statistics() const noexcept
        {
            WorkerStatistics counters = executor_.statistics();
            counters.cache_bytes = cache_.bytes();
            counters.cache_evictions = cache_.evictions();
            counters.registrations = link_.registrations();
            counters.reconnects = link_.reconnects();
            return counters;
        }

        void WorkerAgent::Impl::on_peer_connected(PeerID peer, const PeerDescription& info)
        {
            if (phase_.load() == Phase::Stopped)
            {
                transport_->close_peer(peer);
                return;
            }

            connection_.open(peer, info.endpoint);
            SR_LOG_INFO(K_DISTRIBUTED_LOG_CATEGORY, "connected to master {} (peer {})",
                        info.endpoint, peer.value);
            link_.on_connected(peer);
        }

        void WorkerAgent::Impl::on_frame(PeerID peer, MessageType type, std::uint8_t flags,
                                         SushiRuntime::span<const std::byte> payload)
        {
            link_.note_frame(peer);
            if (router_.route(peer, type, flags, payload) == Wire::RouteStatus::Unhandled)
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY,
                             "master {} sent a {} frame, which a worker does not take; ignored",
                             connection_.endpoint_of(peer), message_type_name(type));
        }

        void WorkerAgent::Impl::on_peer_lost(PeerID peer, const PeerLoss& loss)
        {
            connection_.close(peer);
            apply(link_.on_lost(peer, loss));
        }

        void WorkerAgent::Impl::on_peer_refused(const PeerRefusal& refusal)
        {
            link_.on_refused(refusal);
        }

        void WorkerAgent::Impl::on_connect_abandoned(const std::string& cause)
        {
            apply(link_.on_connect_abandoned(cause));
        }

        WorkerAgent::WorkerAgent(Runtime& runtime, std::shared_ptr<Transport> transport,
                                 sushi_ptr<KernelRegistry> kernels, WorkerAgentOptions options)
            : impl_(std::make_unique<Impl>(SushiRuntime::Internal::ContextAccess::shared(runtime),
                                           runtime.topology(), runtime.graph(),
                                           runtime.interop(), std::move(transport),
                                           std::move(kernels), std::move(options)))
        {

        }

        WorkerAgent::~WorkerAgent()
        {
            impl_->stop();
        }

        TransportResult WorkerAgent::start()
        {
            return impl_->start();
        }

        bool WorkerAgent::step()
        {
            return impl_->step();
        }

        WorkerEnd WorkerAgent::wait_for_end(std::chrono::milliseconds timeout)
        {
            return impl_->wait_for_end(timeout);
        }

        void WorkerAgent::stop() noexcept
        {
            impl_->stop();
        }

        WorkerStatistics WorkerAgent::statistics() const noexcept
        {
            return impl_->statistics();
        }

    } // namespace Distributed
} // namespace SushiRuntime
