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
#include <array>
#include <atomic>
#include <cstdint>
#include <exception>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiLog/text/text_format.hpp>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/distributed/distributed_log_category.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_sink.hpp>
#include <SushiRuntime/pending_tasks/part_end.hpp>
#include <SushiRuntime/cluster_load/offload_policy.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/frame_transport/frame_sending.hpp>
#include <SushiRuntime/link_security/handshake.hpp>
#include <SushiRuntime/wire/message_router.hpp>
#include <SushiRuntime/wire/wire_codec.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>
#include <SushiRuntime/offload_coordination/handle_ownership.hpp>
#include <SushiRuntime/offload_coordination/held_nodes.hpp>
#include <SushiRuntime/offload_coordination/offload_dispatcher.hpp>
#include <SushiRuntime/offload_coordination/producer_table.hpp>
#include <SushiRuntime/offload_coordination/task_resubmission.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>
#include <SushiRuntime/offload_coordination/worker_executor_source.hpp>
#include <SushiRuntime/offload_coordination/worker_part_runner.hpp>

#include <SushiRuntime/cluster_monitor/cluster_monitor.hpp>

#include "ping_clock.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Holds the words a log line uses for each PeerLossCause, by its value. */
            constexpr const char* K_LOSS_CAUSE_WORDS[] = {
                "closed by the peer",      "closed by this master", "read or write failed",
                "write stalled",           "not a SushiRuntime frame",
                "protocol version mismatch", "malformed frame",     "a frame handler failed",
            };

            /** @brief Holds the words a log line uses for each GoodbyeReason, by its value. */
            constexpr const char* K_GOODBYE_REASON_WORDS[] = {
                "unknown reason", "shutdown", "liveness", "detach"};

            /** @brief Holds the words a log line uses for each TaskResultStatus, by its value. */
            constexpr const char* K_RESULT_STATUS_WORDS[] = {
                "unknown status",   "succeeded",         "the kernel failed",
                "an output could not be allocated",      "an input did not arrive",
                "no kernel for the operation",           "the worker is shutting down",
                "the worker cannot run a part",
            };

            /** @brief Names the endpoint of a transport whose start() reported none. */
            constexpr const char* K_UNNAMED_ENDPOINT = "an unnamed endpoint";

            /** @brief Returns the entry of a word table for a wire value, or its first entry. */
            template <std::size_t Count>
            const char* words_for(const char* const (&table)[Count], std::size_t value) noexcept
            {
                return table[value < Count ? value : 0];
            }

            /** @brief Returns 32 octets of a nonce or a proof as the wire carries them. */
            std::array<std::byte, Wire::K_NONCE_BYTES> to_wire(
                const std::array<std::uint8_t, Wire::K_NONCE_BYTES>& octets) noexcept
            {
                std::array<std::byte, Wire::K_NONCE_BYTES> wire{};
                for (std::size_t index = 0; index < wire.size(); ++index)
                    wire[index] = static_cast<std::byte>(octets[index]);
                return wire;
            }

            /** @brief Returns a count of milliseconds as the u32 a WELCOME field carries. */
            std::uint32_t to_wire_milliseconds(std::chrono::milliseconds duration) noexcept
            {
                const std::int64_t upper = std::numeric_limits<std::uint32_t>::max();
                return static_cast<std::uint32_t>(
                    std::clamp<std::int64_t>(duration.count(), 0, upper));
            }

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
                timings.handshake_timeout = options.handshake_timeout;
                return timings;
            }

            /** @brief Returns the cause of a loss in words, with the transport's detail. */
            std::string describe(const PeerLoss& loss)
            {
                std::string words =
                    words_for(K_LOSS_CAUSE_WORDS, static_cast<std::size_t>(loss.cause));
                if (!loss.text.empty())
                    words += " (" + loss.text + ")";
                return words;
            }
        } // namespace

        /**
         * @brief Holds the master's bricks and the handlers that call them in turn.
         *
         * It is the transport's event receiver. Each handler runs on the reader thread of the
         * peer that sent the frame and holds no lock of its own between two brick calls.
         */
        struct DistributedCoordinator::Impl final : public TransportEvents
        {
            /** @brief Names the router of one frame: peer, flags, payload. */
            using Router =
                Wire::MessageRouter<PeerID, std::uint8_t, SushiRuntime::span<const std::byte>>;

            /** @brief Describes what retire_peer() found and returned to the scheduler. */
            struct RetiredPeer
            {
                /** @brief What the directory knew about the peer. */
                RemovedPeer peer;

                /** @brief The tasks of the worker that went back to the scheduler. */
                std::size_t tasks_returned = 0;
            };

            /** @brief Builds the bricks in the order they are declared and sets the handlers. */
            Impl(SharedBuffers& shared_buffers, std::shared_ptr<Transport> master_transport,
                 ClusterOptions cluster_options, std::uint64_t session, NodeFacts master)
                : options(std::move(cluster_options)),
                  buffers(shared_buffers),
                  transport(require_transport(std::move(master_transport))),
                  directory(options.secret.bytes(), policy_or_default(options.policy)),
                  exchange(buffers, options.chunk_bytes),
                  dispatcher(buffers, directory, pending, *transport, held, producers,
                             std::move(master)),
                  monitor(directory, pending, held, buffers, exchange, *transport,
                          monitor_options(options), clock),
                  session_id(session)
            {
                handle(&Impl::on_hello);
                handle(&Impl::on_proof);
                handle(&Impl::on_goodbye);
                handle(&Impl::on_task_accepted);
                handle(&Impl::on_task_result);
                handle(&Impl::on_buffer_request);
                handle(&Impl::on_buffer_chunk);
                handle(&Impl::on_buffer_abort);
                handle(&Impl::on_pong);
                handle(&Impl::on_heartbeat);
            }

            /**
             * @brief Sets the handler of one message type: decode, then call a member.
             *
             * A payload that does not decode closes the peer and reaches no member.
             * @tparam Message A wire message: it names its type as K_TYPE and has decode().
             */
            template <typename Message>
            void handle(void (Impl::*member)(PeerID, std::uint8_t, const Message&))
            {
                router.set_handler(
                    Message::K_TYPE,
                    [this, member](PeerID peer, std::uint8_t flags,
                                   SushiRuntime::span<const std::byte> payload)
                    {
                        Message message;
                        const Wire::DecodeResult decoded = Message::decode(payload, message);
                        if (decoded.ok())
                        {
                            (this->*member)(peer, flags, message);
                            return;
                        }

                        drop_malformed(
                            peer, SushiLog::format_text(
                                      "sent a malformed {} frame ({} bytes): decoding stopped "
                                      "at offset {} with status {}",
                                      message_type_name(Message::K_TYPE), payload.size(),
                                      decoded.offset, static_cast<int>(decoded.status)));
                    });
            }

            /** @brief Adds a connection that owes HELLO to the directory. */
            void on_peer_connected(PeerID peer, const PeerDescription& info) override
            {
                directory.add_peer(peer, info.endpoint, std::chrono::steady_clock::now());
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "peer {} connected from {}; it owes HELLO", peer.value,
                             info.endpoint);
            }

            /** @brief Refreshes the peer's liveness and routes a frame the directory admits. */
            void on_frame(PeerID peer, MessageType type, std::uint8_t flags,
                          SushiRuntime::span<const std::byte> payload) override
            {
                if (!directory.admits(peer, type))
                    return;

                directory.note_frame(peer, std::chrono::steady_clock::now());
                if (router.route(type, peer, flags, payload) == Wire::RouteStatus::Unhandled)
                    drop_peer(peer, SushiLog::format_text(
                                        "sent {}, which a master does not take",
                                        message_type_name(type)));
            }

            /** @brief Returns a lost worker's tasks to the scheduler and logs the loss once. */
            void on_peer_lost(PeerID peer, const PeerLoss& loss) override
            {
                const RetiredPeer retired = retire_peer(peer);
                if (!retired.peer.known)
                    return;

                if (loss.cause == PeerLossCause::BadMagic ||
                    loss.cause == PeerLossCause::MalformedFrame)
                    closed_malformed.fetch_add(1, std::memory_order_relaxed);

                if (loss.cause == PeerLossCause::VersionMismatch)
                {
                    rejected_version.fetch_add(1, std::memory_order_relaxed);
                    SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY, "{} (peer {}) speaks protocol v{}, this master v{}; build both "
                                 "from one commit; closed, {} tasks returned to the scheduler",
                                 retired.peer.endpoint, peer.value, loss.peer_version,
                                 Wire::K_PROTOCOL_VERSION, retired.tasks_returned);
                    return;
                }

                log_retired(peer, retired, describe(loss),
                            loss.cause == PeerLossCause::ClosedLocally);
            }

            /** @brief Records that a transport gave up connecting; a master's never does. */
            void on_connect_abandoned(const std::string& cause) override
            {
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "a master-side transport reported an abandoned connect: {}", cause);
            }

            /** @brief Answers HELLO with CHALLENGE, or with WELCOME for a registered worker. */
            void on_hello(PeerID peer, std::uint8_t /*flags*/, const Wire::HelloMessage& hello)
            {
                const Result<HandshakeNonce> drawn = make_nonce();
                if (!drawn)
                {
                    SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY, "worker {} said HELLO and no CHALLENGE answers it: {}",
                                 peer.value, drawn.error().message);
                    return;
                }
                const HandshakeNonce master_nonce = *drawn;
                const HelloReply reply = directory.accept_hello(peer, hello, master_nonce);
                if (reply.step == HandshakeStep::AlreadyRegistered)
                {
                    SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "worker {} says HELLO again, so its WELCOME was lost; WELCOME "
                                 "is sent again",
                                 peer.value);
                    send_welcome(peer);
                    return;
                }
                if (reply.step != HandshakeStep::Accepted)
                    return;

                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "peer {} says HELLO as \"{}\", build {}", peer.value,
                             hello.node_name, hello.build_id);

                Wire::ChallengeMessage challenge;
                challenge.master_nonce = to_wire(master_nonce.bytes);
                challenge.master_proof = to_wire(reply.master_proof);
                challenge.session_id = session_id;
                send_control(peer, challenge);
            }

            /** @brief Answers PROOF with WELCOME, or with REJECT and a close. */
            void on_proof(PeerID peer, std::uint8_t /*flags*/, const Wire::ProofMessage& proof)
            {
                const std::chrono::steady_clock::time_point now =
                    std::chrono::steady_clock::now();
                const HandshakeStep step = directory.accept_proof(peer, proof, now);
                if (step == HandshakeStep::Accepted)
                {
                    send_welcome(peer);
                    log_registered(peer, proof.ops.size());
                    reoffer_held();
                    return;
                }

                if (step != HandshakeStep::AuthenticationFailed)
                    return;

                rejected_authentication.fetch_add(1, std::memory_order_relaxed);
                Wire::RejectMessage reject;
                reject.reason = Wire::RejectReason::Authentication;
                reject.sender_version = Wire::K_PROTOCOL_VERSION;
                reject.text = "the proof does not match this master's secret";
                send_control(peer, reject);
                drop_peer(peer, "failed authentication");
            }

            /** @brief Returns a leaving worker's tasks at once and closes its connection. */
            void on_goodbye(PeerID peer, std::uint8_t /*flags*/,
                            const Wire::GoodbyeMessage& goodbye)
            {
                std::string cause = "said GOODBYE (";
                cause += words_for(K_GOODBYE_REASON_WORDS,
                                   static_cast<std::size_t>(goodbye.reason));
                cause += ")";
                if (!goodbye.text.empty())
                    cause.append(": ").append(goodbye.text);
                drop_peer(peer, cause);
            }

            /** @brief Records that a worker confirmed a dispatch. */
            void on_task_accepted(PeerID peer, std::uint8_t /*flags*/,
                                  const Wire::TaskAcceptedMessage& accepted)
            {
                pending.acknowledge(accepted.task_id, peer);
            }

            /**
             * @brief Settles the task of a result: completed when every output arrived whole,
             *        resubmitted otherwise. A result whose task is not pending changes nothing.
             */
            void on_task_result(PeerID peer, std::uint8_t /*flags*/,
                                const Wire::TaskResultMessage& result)
            {
                std::optional<PendingTask> task = pending.take(result.task_id, peer);
                if (!task.has_value())
                    return;
                if (task->part.has_value())
                {
                    settle_part(peer, result, *task);
                    return;
                }

                const bool is_whole =
                    result.status == Wire::TaskResultStatus::Succeeded &&
                    exchange.finish_task(task->task_id,
                                         SushiRuntime::span<const BufferHandle>(
                                             task->outputs.data(), task->outputs.size()));
                if (is_whole)
                {
                    // The count rises before the scheduler can end the run that reads it.
                    completed_remote.fetch_add(1, std::memory_order_relaxed);
                    directory.release_inflight(peer);
                    producers.settle(task->task_id,
                                     SushiRuntime::span<const BufferHandle>(task->outputs.data(),
                                                                            task->outputs.size()));
                    dispatcher.complete_remote(*task->node);
                    sink->complete_remote(*task->node);

                    // The worker has a free slot, which a node held for it may take.
                    reoffer_held();
                    return;
                }

                const std::size_t resubmitted =
                    resubmit(SushiRuntime::span<PendingTask>(&*task, 1));
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "task {} came back from worker {} without a whole result ({}); {} "
                             "resubmitted",
                             result.task_id, peer.value,
                             words_for(K_RESULT_STATUS_WORDS,
                                       static_cast<std::size_t>(result.status)),
                             resubmitted);
            }

            /**
             * @brief Ends a part a worker answered: one share of its node when every run arrived, else the part
             *        runs on this machine; a worker that runs no part is refused parts first.
             */
            void settle_part(PeerID peer, const Wire::TaskResultMessage& result, PendingTask& task)
            {
                const bool is_whole =
                    result.status == Wire::TaskResultStatus::Succeeded &&
                    exchange.finish_task(task.task_id, SushiRuntime::span<const BufferHandle>(
                                                           task.outputs.data(), task.outputs.size()));
                if (!is_whole)
                {
                    if (result.status == Wire::TaskResultStatus::PartUnsupported)
                        directory.refuse_parts(peer);
                    SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "part task {} came back from worker {} without a whole "
                                 "result ({}); the part runs on this machine",
                                 result.task_id, peer.value,
                                 words_for(K_RESULT_STATUS_WORDS, static_cast<std::size_t>(result.status)));
                    resubmit(SushiRuntime::span<PendingTask>(&task, 1));
                    return;
                }
                completed_remote.fetch_add(1, std::memory_order_relaxed);
                directory.release_inflight(peer);
                task.part->end->complete(*task.node);
                reoffer_held();
            }

            /** @brief Hands the peer's writer a stream of the requested buffer version. */
            void on_buffer_request(PeerID peer, std::uint8_t /*flags*/,
                                   const Wire::BufferRequestMessage& request)
            {
                pending.note_chunk(peer, std::chrono::steady_clock::now());
                const SendStatus sent = transport->send_stream(
                    peer, exchange.serve_pull(request.id, request.version));
                if (sent != SendStatus::Queued)
                    SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "pull of buffer {} version {} by worker {} was not queued "
                                 "(status {}); the worker's pull timeout fails the task",
                                 request.id.to_low_word(), request.version, peer.value,
                                 static_cast<int>(sent));
            }

            /** @brief Writes one output chunk in place when both halves of the fence pass. */
            void on_buffer_chunk(PeerID peer, std::uint8_t flags,
                                 const Wire::BufferChunkMessage& chunk)
            {
                if (!pending.expects_output(chunk.task_id, peer, chunk.handle.id,
                                            chunk.handle.version))
                {
                    fenced_chunks.fetch_add(1, std::memory_order_relaxed);
                    return;
                }

                const auto now = std::chrono::steady_clock::now();
                pending.note_chunk(peer, now);
                const bool is_last = (flags & Wire::K_FRAME_FLAG_LAST_CHUNK) != 0;
                directory.note_output_chunk(peer, chunk.data.size(), is_last, now);
                if (exchange.apply_output_chunk(peer, chunk, is_last) == ChunkStatus::Malformed)
                    drop_malformed(peer,
                                   "sent a BUFFER_CHUNK whose purpose, size or offset is wrong");
            }

            /** @brief Forgets the progress of an output transfer its worker gave up. */
            void on_buffer_abort(PeerID peer, std::uint8_t /*flags*/,
                                 const Wire::BufferAbortMessage& abort)
            {
                if (pending.expects_output(abort.task_id, peer, abort.id, abort.version))
                    exchange.forget_task(abort.task_id);
            }

            /** @brief Records the round trip of a PING and the worker's free memory. */
            void on_pong(PeerID peer, std::uint8_t /*flags*/, const Wire::PongMessage& pong)
            {
                directory.note_pong(peer, ping_round_trip_micros(pong.token), pong.free_mem);
            }

            /** @brief Records a worker's load and which tasks it still holds. */
            void on_heartbeat(PeerID peer, std::uint8_t /*flags*/,
                              const Wire::HeartbeatMessage& heartbeat)
            {
                directory.note_heartbeat(peer, heartbeat.queue_depth, heartbeat.cache_bytes);
                pending.note_heartbeat(peer, heartbeat.oldest_held_task_id);
            }

            /** @brief Queues one control frame; a refusal is left to the peer's own timeouts. */
            template <typename Message>
            void send_control(PeerID peer, const Message& message)
            {
                const SendStatus sent = send_message(*transport, peer, message);
                if (sent != SendStatus::Queued)
                    SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "{} for peer {} was not queued (status {})",
                                 message_type_name(Message::K_TYPE), peer.value,
                                 static_cast<int>(sent));
            }

            /** @brief Sends a registered worker its WELCOME: its id and the session's timings. */
            void send_welcome(PeerID peer)
            {
                Wire::WelcomeMessage welcome;
                welcome.worker_id = peer.value;
                welcome.liveness_timeout_ms = to_wire_milliseconds(monitor.liveness_timeout());
                welcome.ping_interval_ms = to_wire_milliseconds(monitor.period());
                welcome.chunk_bytes = options.chunk_bytes;
                send_control(peer, welcome);
            }

            /** @brief Offers every held node again; the worker its rule waits for may be back. */
            void reoffer_held() noexcept
            {
                std::vector<Internal::Graph::Node*> nodes;
                try
                {
                    held.take_all(nodes);
                }
                catch (const std::exception& error)
                {
                    SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY,
                                 "held nodes were not offered again: {}; "
                                 "the next registration or result offers them",
                                 error.what());
                }
                if (!nodes.empty() && sink != nullptr)
                    reoffer_nodes(nodes, held, *sink);
            }

            /** @brief Counts taken tasks, passes them to resubmit_tasks(), then re-offers held nodes. */
            std::size_t resubmit(SushiRuntime::span<PendingTask> tasks) noexcept
            {
                if (tasks.empty() || sink == nullptr)
                    return 0;

                // The count rises before the scheduler can end the run that reads it.
                redispatched.fetch_add(tasks.size(), std::memory_order_relaxed);
                const std::size_t resubmitted =
                    resubmit_tasks(tasks, buffers, exchange, directory, *sink);

                // A slot freed or a worker left; a held node is decided again.
                reoffer_held();
                return resubmitted;
            }

            /**
             * @brief Forgets a peer and, when it was a worker, returns its tasks.
             *
             * The directory forgets a peer once, so of two calls for one peer the second finds
             * it unknown and returns nothing.
             */
            RetiredPeer retire_peer(PeerID peer)
            {
                RetiredPeer retired;
                retired.peer = directory.remove_peer(peer);
                if (!retired.peer.registered)
                    return retired;

                // The count rises before the worker's tasks go back to the scheduler.
                peers_lost.fetch_add(1, std::memory_order_relaxed);

                std::vector<PendingTask> tasks;
                pending.take_for_worker(peer, tasks);

                // Each version the worker alone held is rebuilt by its producer, which runs first.
                std::vector<LostInstance> lost;
                producers.lose(peer, lost);
                const std::size_t rebuilt_elsewhere = order_for_rebuild(
                    SushiRuntime::span<const LostInstance>(lost.data(), lost.size()), tasks);
                if (!lost.empty())
                    SR_LOG_INFO(K_DISTRIBUTED_LOG_CATEGORY,
                                "worker {} held {} current versions; their producers run again, "
                                "{} of them through another removal",
                                peer.value, lost.size(), rebuilt_elsewhere);

                retired.tasks_returned =
                    resubmit(SushiRuntime::span<PendingTask>(tasks.data(), tasks.size()));
                return retired;
            }

            /** @brief Logs one line for a peer retire_peer() forgot. */
            void log_retired(PeerID peer, const RetiredPeer& retired, const std::string& cause,
                             bool is_logged_elsewhere)
            {
                if (retired.peer.registered)
                {
                    SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY, "worker {} \"{}\" {} lost: {}; {} tasks returned to the "
                                "scheduler",
                                peer.value, retired.peer.name, retired.peer.endpoint, cause,
                                retired.tasks_returned);
                    return;
                }

                if (is_logged_elsewhere)
                    SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "{} (peer {}) closed before it registered: {}",
                                 retired.peer.endpoint, peer.value, cause);
                else
                    SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY, "{} (peer {}) closed before it registered: {}",
                                retired.peer.endpoint, peer.value, cause);
            }

            /**
             * @brief Closes a peer for a stated cause, returns its tasks and logs one line.
             * @return False when the directory had forgotten the peer, so nothing was logged.
             */
            bool drop_peer(PeerID peer, const std::string& cause)
            {
                // Sends to the peer fail from here, so a dispatch racing this is undone.
                transport->close_peer(peer);

                const RetiredPeer retired = retire_peer(peer);
                if (retired.peer.known)
                    log_retired(peer, retired, cause, false);
                return retired.peer.known;
            }

            /** @brief Closes a peer for a frame that does not decode and counts it once. */
            void drop_malformed(PeerID peer, const std::string& cause)
            {
                if (drop_peer(peer, cause))
                    closed_malformed.fetch_add(1, std::memory_order_relaxed);
            }

            /** @brief Logs the line of a worker that has just registered. */
            void log_registered(PeerID peer, std::size_t kernel_count)
            {
                const std::optional<WorkerIdentity> worker = directory.identity(peer);
                if (!worker.has_value())
                    return;

                SR_LOG_INFO(K_DISTRIBUTED_LOG_CATEGORY, "worker {} \"{}\" {} registered, {} kernels, build {}", peer.value,
                            worker->name, worker->endpoint, kernel_count, worker->build_id);
            }

            /// @brief The secret, the policy, the kernels kept alive and the timings.
            ClusterOptions options;

            /// @brief Names and versions of the shared buffers; owned by Cluster::State.
            SharedBuffers& buffers;

            /// @brief Carries every frame; this object is its only event receiver.
            std::shared_ptr<Transport> transport;

            /// @brief Sessions, handshake state and the load of each worker.
            WorkerDirectory directory;

            /// @brief Lists the devices of the alive workers as executors a plan may cut parts onto.
            WorkerExecutorSource executors{directory};

            /// @brief The tasks out on a worker and the nodes they own.
            PendingTasks pending;

            /// @brief The nodes a rule holds until their worker registers or the bound passes.
            HeldNodes held;

            /// @brief Pull streams and the progress of incoming outputs.
            BufferExchange exchange;

            /// @brief The producer of each handle's current version and who holds it.
            ProducerTable producers;

            /// @brief Marks and dispatches nodes.
            OffloadDispatcher dispatcher;

            /// @brief The clock the monitor reads.
            SteadyClock clock;

            /// @brief The thread for pings, liveness and deadlines.
            ClusterMonitor monitor;

            /// @brief Sends the parts a plan cut onto a worker's device.
            WorkerPartRunner part_runner{buffers, exchange, directory, pending, *transport};

            /// @brief The handler of each message type a master takes.
            Router router;

            /// @brief Identifies this coordinator to workers that reconnect.
            std::uint64_t session_id;

            /// @brief Takes nodes back; set by bind() before any thread starts.
            Internal::Graph::OffloadSink* sink = nullptr;

            /// @brief Set by the first start().
            std::atomic<bool> started{false};

            /// @brief Set by the first stop().
            std::atomic<bool> stopped{false};

            /// @brief Set while the transport runs because this coordinator's start() started it.
            std::atomic<bool> owns_transport_run{false};

            /// @brief Tasks resubmitted by a handler or by stop().
            std::atomic<std::uint64_t> redispatched{0};

            /// @brief Output chunks refused because their task was not pending.
            std::atomic<std::uint64_t> fenced_chunks{0};

            /// @brief Peers whose proof failed.
            std::atomic<std::uint64_t> rejected_authentication{0};

            /// @brief Peers the transport closed for another protocol version.
            std::atomic<std::uint64_t> rejected_version{0};

            /// @brief Registered workers that left.
            std::atomic<std::uint64_t> peers_lost{0};

            /// @brief Peers closed for bad magic, a malformed header or a malformed payload.
            std::atomic<std::uint64_t> closed_malformed{0};

            /// @brief Tasks a worker finished with every output whole.
            std::atomic<std::uint64_t> completed_remote{0};
        };

        DistributedCoordinator::DistributedCoordinator(SharedBuffers& buffers,
                                                       std::shared_ptr<Transport> transport,
                                                       ClusterOptions options,
                                                       std::uint64_t session_id,
                                                       NodeFacts master)
            : impl_(std::make_unique<Impl>(buffers, std::move(transport), std::move(options),
                                           session_id, std::move(master)))
        {

        }

        DistributedCoordinator::~DistributedCoordinator()
        {
            stop();
        }

        void DistributedCoordinator::bind(Internal::Graph::OffloadSink& sink)
        {
            impl_->sink = &sink;
            impl_->dispatcher.bind(sink);
        }

        TransportResult DistributedCoordinator::start()
        {
            Impl& impl = *impl_;
            TransportResult result;
            if (impl.sink == nullptr)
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
            {
                SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY, "distributed master did not start: {}; nothing is left running",
                             result.message);
                return result;
            }
            impl.owns_transport_run.store(true, std::memory_order_release);

            std::string failure;
            try
            {
                impl.monitor.start(*impl.sink);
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
                SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY, "distributed master did not start: {}; the transport is stopped",
                             result.message);
                return result;
            }

            SR_LOG_INFO(K_DISTRIBUTED_LOG_CATEGORY, "distributed master listening on {}, protocol v{}, authentication {}",
                        result.message.empty() ? K_UNNAMED_ENDPOINT : result.message.c_str(),
                        Wire::K_PROTOCOL_VERSION, impl.options.secret.empty() ? "off" : "on");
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
                impl.transport->stop();

            std::vector<PendingTask> tasks;
            std::vector<Internal::Graph::Node*> held;
            try
            {
                impl.pending.drain(tasks);
                impl.held.drain(held);
            }
            catch (const std::exception& error)
            {
                SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY, "distributed master could not drain every pending task: {}; the "
                             "nodes not drained stay with the table and do not run",
                             error.what());
            }
            catch (...)
            {
                SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY, "distributed master could not drain every pending task: unknown "
                             "exception; the nodes not drained stay with the table and do not "
                             "run");
            }

            // Every reader and the monitor are joined, so this thread alone holds the tasks.
            std::size_t returned =
                impl.resubmit(SushiRuntime::span<PendingTask>(tasks.data(), tasks.size()));
            if (impl.sink != nullptr)
                returned += reoffer_nodes(held, impl.held, *impl.sink);
            SR_LOG_INFO(K_DISTRIBUTED_LOG_CATEGORY, "distributed master stopped; {} tasks returned to the scheduler",
                        returned);
        }

        void DistributedCoordinator::prepare(span<const sushi_ptr<Internal::Graph::Node>> nodes,
                                             const std::shared_ptr<const PlacementRules>& rules)
        {
            impl_->dispatcher.prepare(nodes, rules);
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
            impl_->dispatcher.complete_local(node);
        }

        void DistributedCoordinator::share(GlobalHandle handle, std::size_t bytes)
        {
            const OwnershipStatus status = classify_ownership(handle, K_MASTER_MACHINE);
            if (status != OwnershipStatus::Owned)
            {
                SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY,
                            "a handle of machine {} was not shared: machine {} does not own it; "
                            "its nodes stay with their owner",
                            handle.machine(), K_MASTER_MACHINE);
                return;
            }
            impl_->buffers.share(handle, bytes);
        }

        CoordinatorStatistics DistributedCoordinator::statistics() const noexcept
        {
            const Impl& impl = *impl_;
            const OffloadDispatcherStatistics dispatched = impl.dispatcher.statistics();

            CoordinatorStatistics snapshot;
            snapshot.offloaded = dispatched.offloaded;
            snapshot.declined = dispatched.declined;
            snapshot.redispatched = impl.monitor.statistics().redispatched +
                                    impl.redispatched.load(std::memory_order_relaxed);
            snapshot.stale_writebacks = impl.exchange.statistics().stale_writebacks +
                                        impl.fenced_chunks.load(std::memory_order_relaxed);
            snapshot.alive_workers = impl.directory.alive_count();
            return snapshot;
        }

        void DistributedCoordinator::on_retire(GlobalHandle handle) noexcept
        {
            Impl& impl = *impl_;

            try
            {
                const GlobalHandle released = impl.buffers.unshare(handle);
                if (released.is_null())
                    return;

                impl.producers.forget(released);

                std::vector<PeerID> workers;
                impl.directory.list_workers(workers);
                Wire::BufferReleaseMessage release;
                release.id = released;
                for (const PeerID worker : workers)
                    impl.send_control(worker, release);
            }
            catch (const std::exception& error)
            {
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "BUFFER_RELEASE was not sent: {}; the workers' "
                             "cache budgets evict the buffers",
                             error.what());
            }
            catch (...)
            {
                SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "BUFFER_RELEASE was not sent: unknown exception; the "
                             "workers' cache budgets evict the buffers");
            }
        }

        ClusterStatistics DistributedCoordinator::cluster_statistics() const
        {
            const Impl& impl = *impl_;
            const OffloadDispatcherStatistics dispatched = impl.dispatcher.statistics();
            const ClusterMonitorStatistics monitored = impl.monitor.statistics();
            const BufferExchangeStatistics exchanged = impl.exchange.statistics();
            const TransportStatistics moved = impl.transport->statistics();

            ClusterStatistics snapshot;
            snapshot.offloaded = dispatched.offloaded;
            snapshot.declined = dispatched.declined;
            snapshot.redispatched =
                monitored.redispatched + impl.redispatched.load(std::memory_order_relaxed);
            snapshot.stale_writebacks =
                exchanged.stale_writebacks + impl.fenced_chunks.load(std::memory_order_relaxed);
            snapshot.handshake_rejected_auth =
                impl.rejected_authentication.load(std::memory_order_relaxed);
            snapshot.handshake_rejected_version =
                impl.rejected_version.load(std::memory_order_relaxed);
            snapshot.peers_lost = impl.peers_lost.load(std::memory_order_relaxed);
            snapshot.peers_closed_malformed =
                impl.closed_malformed.load(std::memory_order_relaxed);
            snapshot.completed_remote = impl.completed_remote.load(std::memory_order_relaxed);
            snapshot.tasks_reaped_deadline = monitored.tasks_reaped_deadline;
            snapshot.tasks_reaped_unacknowledged = monitored.tasks_reaped_unacknowledged;
            snapshot.tasks_reaped_lost_result = monitored.tasks_reaped_lost_result;
            snapshot.bytes_sent = moved.bytes_sent;
            snapshot.bytes_received = moved.bytes_received;
            snapshot.chunks_sent = exchanged.chunks_sent;
            snapshot.chunks_received = exchanged.chunks_received;
            snapshot.transfers_aborted = exchanged.transfers_aborted;
            snapshot.send_queue_full = dispatched.send_queue_full;
            snapshot.alive_workers = impl.directory.alive_count();
            snapshot.pending_tasks = impl.pending.size();
            snapshot.held_nodes = impl.held.size();
            impl.directory.snapshot(std::chrono::steady_clock::now(), snapshot.workers);
            return snapshot;
        }

        const Internal::Coherence::LinkedExecutorSource& DistributedCoordinator::linked_executors() const noexcept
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
