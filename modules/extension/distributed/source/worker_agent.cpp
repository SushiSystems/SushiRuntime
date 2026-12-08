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

#include <algorithm>
#include <atomic>
#include <condition_variable>
#include <exception>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/version.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/distributed/distributed_log_category.hpp>
#include <SushiRuntime/memory/usm_allocator.hpp>
#include <SushiRuntime/memory/usm_request.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/interop/interop.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/link_security/handshake.hpp>
#include <SushiRuntime/machine/node_facts.hpp>
#include <SushiRuntime/wire/message_router.hpp>
#include <SushiRuntime/wire/wire_codec.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/dispatch_deduplication/dispatch_deduplicator.hpp>

#include <SushiRuntime/dispatch_executor/dispatch_executor.hpp>
#include <SushiRuntime/offload_coordination/device_profile_wire.hpp>
#include <SushiRuntime/partition_session/partition_sessions.hpp>
#include <SushiRuntime/master_link/master_link.hpp>
#include <SushiRuntime/dispatch_executor/worker_buffer_cache.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /**
             * @brief Holds the device the worker's cache lives on and its free memory is read from.
             */
            constexpr std::size_t K_DEVICE_INDEX = 0;

            /** @brief Holds the cache budget of a device that reports no memory size. */
            constexpr std::uint64_t K_FALLBACK_CACHE_BYTES = 1024ull * 1024ull * 1024ull;

            /** @brief Bounds the wait for the master's connection to drain in stop(). */
            constexpr std::chrono::milliseconds K_CLOSE_LIMIT{2000};

            /** @brief Names the payload of a frame as a handler receives it. */
            using Payload = SushiRuntime::span<const std::byte>;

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

            /** @brief Returns the cache budget: the one asked for, or half the device's memory. */
            std::uint64_t resolve_cache_budget(Internal::Execution::RuntimeContext& context,
                                               std::uint64_t requested)
            {
                if (requested != 0)
                    return requested;

                const std::vector<DeviceDescription>& devices = context.devices().devices();
                const std::uint64_t half = devices.size() > K_DEVICE_INDEX
                                               ? devices[K_DEVICE_INDEX].memory_bytes / 2
                                               : 0;
                if (half != 0)
                    return half;

                SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY, "device {} reports no memory size; the worker's buffer cache takes "
                            "{} bytes",
                            K_DEVICE_INDEX, K_FALLBACK_CACHE_BYTES);
                return K_FALLBACK_CACHE_BYTES;
            }

            /**
             * @brief Returns an allocator that keeps cached buffers as recorded shared USM of
             *        the runtime's allocator, on device K_DEVICE_INDEX.
             * @param memory Outlives the allocator.
             * @see modules/extension/distributed/README.md
             */
            CacheAllocator make_cache_allocator(Internal::Memory::USMAllocator& memory)
            {
                CacheAllocator allocator;
                allocator.allocate = [&memory](std::size_t size_bytes) -> void*
                {
                    try
                    {
                        return memory.allocate(Internal::Memory::USMRequest{Internal::Memory::USMKind::Shared,
                                                                  size_bytes, 0, K_DEVICE_INDEX});
                    }
                    catch (const std::exception& error)
                    {
                        SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY, "cannot allocate {} bytes of worker cache on device {}: {}; "
                                     "the task that needs them fails",
                                     size_bytes, K_DEVICE_INDEX, error.what());
                        return nullptr;
                    }
                    catch (...)
                    {
                        SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY, "cannot allocate {} bytes of worker cache on device {}: "
                                     "unknown exception; the task that needs them fails",
                                     size_bytes, K_DEVICE_INDEX);
                        return nullptr;
                    }
                };
                allocator.release = [&memory](void* address) { memory.release(address, K_DEVICE_INDEX); };
                return allocator;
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
                 * @param topology The facts of the runtime's machine; HELLO reports them.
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

                /** @brief Records the connection and opens the handshake on it. */
                void on_peer_connected(PeerID peer, const PeerDescription& info) override;

                /** @brief Refreshes the master watch, then routes the frame to its brick. */
                void on_frame(PeerID peer, MessageType type, std::uint8_t flags,
                              Payload payload) override;

                /** @brief Forgets the connection and acts on the link's answer. */
                void on_peer_lost(PeerID peer, const PeerLoss& loss) override;

                /** @brief Ends the link and logs the transport's cause when that ended it. */
                void on_connect_abandoned(const std::string& cause) override;

            private:
                /** @brief Names how far the agent's life has come. */
                enum class Phase : std::uint8_t
                {
                    Built,   /**< start() has not been called. */
                    Started, /**< start() ran; stop() has work to do. */
                    Stopped, /**< stop() ran, or start() failed. */
                };

                /** @brief Names the routing table: peer, flag byte and payload per frame. */
                using Router = Wire::MessageRouter<PeerID, std::uint8_t, Payload>;

                /** @brief Returns what the link tells the master and how it probes this worker. */
                [[nodiscard]] MasterLinkOptions make_link_options(const KernelRegistry& kernels,
                                                                  const NodeFacts& topology);

                /**
                 * @brief Routes one message type to a handler that receives it decoded.
                 * @tparam Handle Callable as `void(PeerID, std::uint8_t flags, Message&)`.
                 */
                template <typename Message, typename Handle>
                void route(Handle handle);

                /** @brief Fills the routing table, one row per message a worker receives. */
                void build_routes();

                /** @brief Logs a frame that did not decode and closes its connection. */
                void refuse_malformed(PeerID peer, MessageType type, std::size_t length,
                                      const Wire::DecodeResult& decoded);

                /** @brief Acts on the other bricks as a link change asks. */
                void apply(LinkChange change);

                /** @brief Queues a dispatch from the registered master unless it was seen. */
                void accept_dispatch(PeerID peer, Wire::TaskDispatchMessage& dispatch);

                /** @brief Returns the endpoint of a connection for a log line. */
                [[nodiscard]] std::string endpoint_of(PeerID peer) const;

                /**
                 * @brief Closes the registered connection; waits until its queue drained when the
                 *        agent owns threads, and does not wait otherwise.
                 */
                void close_master() noexcept;

                /** @brief Writes the counters as one INFO line. */
                void log_statistics() const noexcept;

                /// @brief Supplies the queues kernels run on and the cache's memory; first, so last
                ///        gone.
                std::shared_ptr<Internal::Execution::RuntimeContext> context_;

                /// @brief Carries every frame; the agent is its only receiver.
                std::shared_ptr<Transport> transport_;

                /// @brief The settings; owns the secret the link borrows.
                WorkerAgentOptions options_;

                /// @brief Guards connected_ and endpoint_.
                mutable std::mutex mutex_;

                /// @brief Wakes close_master() when a connection ends.
                std::condition_variable connection_changed_;

                /// @brief The connection that is open; 0 for none.
                PeerID connected_;

                /// @brief The master's address and port on that connection.
                std::string endpoint_;

                /// @brief How far the agent's life has come.
                std::atomic<Phase> phase_{Phase::Built};

                /// @brief The buffers of the tasks; destroyed after the transport stopped.
                WorkerBufferCache cache_;

                /// @brief The task ids seen in the master's session.
                DispatchDeduplicator deduplicator_;

                /// @brief The clock the link and the executor read.
                std::shared_ptr<const Clock> clock_;

                /// @brief The handshake, the heartbeat and the master watch.
                MasterLink link_;

                /// @brief The job queue and the exec thread.
                DispatchExecutor executor_;

                /// @brief Maps each message type to the brick that owns it.
                Router router_;
        };

        WorkerAgent::Impl::Impl(std::shared_ptr<Internal::Execution::RuntimeContext> context,
                                const NodeFacts& topology, Graph graph, Interop interop,
                                std::shared_ptr<Transport> transport,
                                sushi_ptr<KernelRegistry> kernels, WorkerAgentOptions options)
            : context_(std::move(context)),
              transport_(require_transport(std::move(transport))),
              options_(std::move(options)),
              cache_(make_cache_allocator(context_->memory()),
                     resolve_cache_budget(*context_, options_.cache_bytes)),
              clock_(options_.clock != nullptr ? options_.clock : std::make_shared<SteadyClock>()),
              link_(*transport_, options_.secret.bytes(),
                    make_link_options(sealed(*require_kernels(kernels)), topology), make_nonce, *clock_),
              executor_(kernels, cache_, *transport_, context_->devices(), std::move(graph),
                        std::move(interop),
                        DispatchExecutorOptions{options_.max_jobs, options_.pull_idle_timeout,
                                                K_DEVICE_INDEX, context_->execution_engine().runs_queue_bodies()})
        {
            build_routes();
        }

        MasterLinkOptions WorkerAgent::Impl::make_link_options(const KernelRegistry& kernels,
                                                               const NodeFacts& topology)
        {
            MasterLinkOptions link;
            link.name = options_.name;
            link.operating_system = topology.operating_system;
            link.devices = topology.devices;
            // A worker reports the static profile its runtime prices each device by; one with none reports none.
            const std::shared_ptr<const Internal::Coherence::CostModel> costs =
                context_->partitioning().profiles().model();
            for (const DeviceFacts& device : topology.devices)
            {
                const Internal::Coherence::DeviceProfile* profile =
                    costs != nullptr ? costs->profile(device.key) : nullptr;
                link.device_profiles.push_back(profile != nullptr ? reported_profile(*profile)
                                                                  : Wire::HelloDeviceProfile{});
            }
            link.labels = topology.labels;
            link.build_id = runtime_version_string();
            link.ops = kernels.known_ops();
            link.max_jobs = static_cast<std::uint32_t>(std::min<std::size_t>(
                options_.max_jobs, std::numeric_limits<std::uint32_t>::max()));
            link.cache_budget = cache_.budget();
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
                return context_->devices().free_memory(K_DEVICE_INDEX);
            };
            return link;
        }

        template <typename Message, typename Handle>
        void WorkerAgent::Impl::route(Handle handle)
        {
            router_.set_handler(
                Message::K_TYPE,
                [this, handle = std::move(handle)](PeerID peer, std::uint8_t flags,
                                                   Payload payload)
                {
                    Message message;
                    const Wire::DecodeResult decoded = Message::decode(payload, message);
                    if (!decoded.ok())
                    {
                        refuse_malformed(peer, Message::K_TYPE, payload.size(), decoded);
                        return;
                    }
                    handle(peer, flags, message);
                });
        }

        void WorkerAgent::Impl::build_routes()
        {
            route<Wire::ChallengeMessage>(
                [this](PeerID peer, std::uint8_t, Wire::ChallengeMessage& challenge)
                {
                    apply(link_.on_challenge(peer, challenge));
                });
            route<Wire::WelcomeMessage>(
                [this](PeerID peer, std::uint8_t, Wire::WelcomeMessage& welcome)
                {
                    apply(link_.on_welcome(peer, welcome));
                });
            route<Wire::RejectMessage>(
                [this](PeerID peer, std::uint8_t, Wire::RejectMessage& reject)
                {
                    apply(link_.on_reject(peer, reject));
                });
            route<Wire::GoodbyeMessage>(
                [this](PeerID peer, std::uint8_t, Wire::GoodbyeMessage& goodbye)
                {
                    link_.on_goodbye(peer, goodbye);
                });
            route<Wire::PingMessage>(
                [this](PeerID peer, std::uint8_t, Wire::PingMessage& ping)
                {
                    link_.on_ping(peer, ping);
                });
            route<Wire::TaskDispatchMessage>(
                [this](PeerID peer, std::uint8_t, Wire::TaskDispatchMessage& dispatch)
                {
                    accept_dispatch(peer, dispatch);
                });
            route<Wire::BufferChunkMessage>(
                [this](PeerID, std::uint8_t flags, Wire::BufferChunkMessage& chunk)
                {
                    if (chunk.purpose == Wire::ChunkPurpose::PullReply)
                        cache_.accept_chunk(chunk, (flags & Wire::K_FRAME_FLAG_LAST_CHUNK) != 0);
                });
            route<Wire::BufferAbortMessage>(
                [this](PeerID, std::uint8_t, Wire::BufferAbortMessage& abort)
                {
                    cache_.abort_transfer(abort.id, abort.version);
                });
            route<Wire::BufferReleaseMessage>(
                [this](PeerID, std::uint8_t, Wire::BufferReleaseMessage& release)
                {
                    cache_.release(release.id);
                });
        }

        void WorkerAgent::Impl::refuse_malformed(PeerID peer, MessageType type,
                                                 std::size_t length,
                                                 const Wire::DecodeResult& decoded)
        {
            SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY, "master {} sent a malformed {} frame ({} bytes): the field at offset {} "
                        "did not decode (codec status {}); closing the connection",
                        endpoint_of(peer), message_type_name(type), length, decoded.offset,
                        static_cast<int>(decoded.status));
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
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "task {}: dispatched on peer {}, which is not registered; ignored",
                             task_id, peer.value);
                return;
            }

            if (!deduplicator_.mark_seen(task_id))
                return;

            const EnqueueStatus status =
                executor_.enqueue(peer, std::move(dispatch), link_.chunk_bytes());
            if (status == EnqueueStatus::QueueFull)
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "task {}: the job queue holds {} tasks, its bound; nothing is sent "
                             "and the master takes the task back",
                             task_id, options_.max_jobs);
        }

        std::string WorkerAgent::Impl::endpoint_of(PeerID peer) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (connected_ == peer && !endpoint_.empty())
                return endpoint_;
            return "(peer " + std::to_string(peer.value) + ")";
        }

        TransportResult WorkerAgent::Impl::start()
        {
            Phase expected = Phase::Built;
            if (!phase_.compare_exchange_strong(expected, Phase::Started))
                return TransportResult{TransportStatus::AlreadyStarted,
                                       "the worker agent was started before"};

            // A fact HELLO cannot carry is refused before any thread runs or any peer is dialled.
            if (std::optional<std::string> problem = link_.unsendable_fact())
            {
                phase_.store(Phase::Stopped);
                SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY, "worker agent did not start: {}",
                             *problem);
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
                SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY, "worker agent did not start: {}; no thread of the agent is left "
                             "running",
                             result.message);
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

                std::unique_lock<std::mutex> lock(mutex_);
                const bool closed = connection_changed_.wait_for(
                    lock, K_CLOSE_LIMIT, [&] { return connected_ != *master; });
                if (!closed)
                    SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY, "master {} did not take the worker's last frames within {} ms; "
                                "GOODBYE may be lost and the master then waits for its liveness "
                                "timeout",
                                endpoint_, K_CLOSE_LIMIT.count());
            }
            catch (const std::exception& error)
            {
                SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY, "could not close the master's connection in order: {}; the "
                            "transport's stop closes it",
                            error.what());
            }
        }

        void WorkerAgent::Impl::log_statistics() const noexcept
        {
            try
            {
                const WorkerStatistics counters = statistics();
                SR_LOG_INFO(K_DISTRIBUTED_LOG_CATEGORY, "worker stopped: {} tasks run; failed: {} kernel, {} output "
                            "allocation, {} input unavailable, {} unknown operation, {} shutting "
                            "down, {} part unsupported; cache {} bytes, {} evictions; {} reconnects",
                            counters.tasks_run, counters.tasks_failed_kernel,
                            counters.tasks_failed_output_allocation,
                            counters.tasks_failed_input_unavailable,
                            counters.tasks_failed_unknown_operation,
                            counters.tasks_failed_shutting_down, counters.tasks_failed_part_unsupported,
                            counters.cache_bytes,
                            counters.cache_evictions, counters.reconnects);
            }
            catch (const std::exception& error)
            {
                SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY, "could not log the worker's statistics: {}", error.what());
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

            {
                const std::lock_guard<std::mutex> lock(mutex_);
                connected_ = peer;
                endpoint_ = info.endpoint;
            }

            SR_LOG_INFO(K_DISTRIBUTED_LOG_CATEGORY, "connected to master {} (peer {})", info.endpoint, peer.value);
            link_.on_connected(peer);
        }

        void WorkerAgent::Impl::on_frame(PeerID peer, MessageType type, std::uint8_t flags,
                                         Payload payload)
        {
            link_.note_frame(peer);
            if (router_.route(type, peer, flags, payload) == Wire::RouteStatus::Unhandled)
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "master {} sent a {} frame, which a worker does not take; ignored",
                             endpoint_of(peer), message_type_name(type));
        }

        void WorkerAgent::Impl::on_peer_lost(PeerID peer, const PeerLoss& loss)
        {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                if (connected_ == peer)
                    connected_ = PeerID{};
            }
            connection_changed_.notify_all();

            apply(link_.on_lost(peer, loss));
        }

        void WorkerAgent::Impl::on_connect_abandoned(const std::string& cause)
        {
            const LinkChange change = link_.on_connect_abandoned();
            if (change == LinkChange::Ended)
                SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY, "the transport gave up on the master: {}; this worker stops serving",
                            cause);
            else
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "the transport gave up on the master while this worker stops: {}",
                             cause);
            apply(change);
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
