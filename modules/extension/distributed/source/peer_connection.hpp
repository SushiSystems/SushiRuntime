/**************************************************************************/
/* peer_connection.hpp                                                    */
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
 * @file peer_connection.hpp
 * @brief Declares PeerConnection, one TCP connection with its reader, writer and outbox.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/frame_transport/guarded_events.hpp>
#include <SushiRuntime/frame_transport/outbox.hpp>
#include <SushiRuntime/link_security/frame_decoder.hpp>
#include <SushiRuntime/link_security/frame_encoder.hpp>
#include <SushiRuntime/network_socket/socket.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>

#include "proved_link.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Holds the settings TCPTransport gives each connection.
         */
        struct PeerConnectionOptions
        {
            /** @brief Most control frames the outbox queues. */
            std::size_t control_queue_frames = 4096;

            /** @brief Ends the connection with WriteStalled when no byte leaves for this long. */
            std::chrono::milliseconds write_idle_timeout{5000};

            /** @brief Bounds how long close() keeps writing queued control frames. */
            std::chrono::milliseconds close_linger{1000};
        };

        /**
         * @brief Runs one proved connection: a reader thread, a writer thread and an outbox.
         *
         * The reader checks each frame, reads the payload into one reused buffer and makes
         * every event of the peer, on_peer_connected() first and on_peer_lost() last, so they
         * never overlap. The connection is the outbox's only popper. It owns no
         * mutex of its own; push, close and the counters may be called from any thread.
         */
        class SUSHIRUNTIME_API PeerConnection final
        {
            public:
                /**
                 * @brief Takes a connected socket; no thread runs until start().
                 * @param peer The id the transport's peer table gave the connection.
                 * @param info What on_peer_connected() reports.
                 * @param events Outlives the connection; in TCPTransport an adapter that also
                 *        updates the peer table, so the table learns of the loss first.
                 */
                PeerConnection(PeerID peer, ProvedLink link, const PeerConnectionOptions& options,
                               TransportEvents& events);

                /** @brief Calls stop(). */
                ~PeerConnection();

                PeerConnection(const PeerConnection&) = delete;
                PeerConnection& operator=(const PeerConnection&) = delete;
                PeerConnection(PeerConnection&&) = delete;
                PeerConnection& operator=(PeerConnection&&) = delete;

                /** @brief Starts the two threads; called once, by the thread that built this. */
                void start();

                /** @brief Queues a control frame; see Outbox::push_control(). */
                [[nodiscard]] SendStatus send(MessageType type,
                                              SushiRuntime::span<const std::byte> payload);

                /** @brief Queues a stream; see Outbox::push_stream(). */
                [[nodiscard]] SendStatus send_stream(std::unique_ptr<FrameSource> source);

                /**
                 * @brief Closes the outbox and returns; the threads end on their own.
                 *
                 * The writer writes the control frames left for at most close_linger, then shuts
                 * the socket and the reader reports ClosedLocally. A write that has waited
                 * close_linger is shut here; one that waited less runs to write_idle_timeout and
                 * reports WriteStalled. Callable from an event of this peer, and more than once.
                 */
                void close() noexcept;

                /**
                 * @brief Shuts the socket down and joins both threads, with no on_peer_lost().
                 * @pre The caller is neither thread of this connection.
                 */
                void stop() noexcept;

                /**
                 * @brief Returns whether both threads have ended, so stop() will not block.
                 *
                 * The transport reaps finished connections from its accept or connect thread.
                 */
                [[nodiscard]] bool is_finished() const noexcept;

                /** @brief Returns the id the connection was built with. */
                [[nodiscard]] PeerID peer() const noexcept;

                /** @brief Returns the bytes written to the socket, headers included. */
                [[nodiscard]] std::uint64_t bytes_sent() const noexcept;

                /** @brief Returns the bytes read from the socket, headers included. */
                [[nodiscard]] std::uint64_t bytes_received() const noexcept;

            private:
                /**
                 * @brief Runs the reader: events, frames, then the loss.
                 *
                 * An event that throws ends the connection with HandlerFailed.
                 */
                void read_loop() noexcept;

                /**
                 * @brief Reads and checks one frame.
                 * @param body Receives the payload at its front; it grows and never shrinks.
                 * @return The loss that ends the connection, or nothing.
                 */
                [[nodiscard]] std::optional<PeerLoss> read_frame(std::vector<std::byte>& body);

                /** @brief Fills a buffer from the socket and counts what arrived. */
                [[nodiscard]] SocketResult read_counted(SushiRuntime::span<std::byte> bytes);

                /** @brief Describes a read that ended the connection. */
                [[nodiscard]] PeerLoss loss_of_read(const SocketResult& read) const;

                /** @brief Runs the writer: pops the outbox and writes each frame. */
                void write_loop() noexcept;

                /**
                 * @brief Writes bytes to the socket, counts them and times the call.
                 *
                 * write_began_ticks_ holds the start of the call while it runs, which is how
                 * close() sees a write that waits.
                 */
                [[nodiscard]] SocketResult write_timed(SushiRuntime::span<const std::byte> bytes,
                                                       std::chrono::milliseconds limit);

                /**
                 * @brief Returns whether the writer has waited in one socket write for
                 *        close_linger or longer.
                 *
                 * Such a write has had the time close() grants the writer, so close() shuts
                 * the socket instead of waiting for write_idle_timeout.
                 */
                [[nodiscard]] bool has_spent_linger() const noexcept;

                /// @brief The id the transport gave the connection.
                PeerID peer_;

                /// @brief The socket both threads use; shutdown() is the only cross-thread call.
                Socket socket_;

                /// @brief What on_peer_connected() reports.
                PeerDescription info_;

                /// @brief The settings the transport gave.
                PeerConnectionOptions options_;

                /// @brief Makes this peer's events.
                GuardedEvents events_;

                /// @brief Gives each frame its form on the way out; the writer's alone.
                FrameEncoder encoder_;

                /// @brief Checks each frame on the way in; the reader's alone.
                FrameDecoder decoder_;

                /// @brief What the writer is owed.
                Outbox outbox_;

                /// @brief Makes the peer's events and reads its frames.
                std::thread reader_;

                /// @brief Drains the outbox into the socket.
                std::thread writer_;

                /// @brief Counts the threads still running.
                std::atomic<int> running_threads_{0};

                /// @brief Set by close() so the reader reports ClosedLocally.
                std::atomic<bool> closed_locally_{false};

                /// @brief Set by stop() so the reader reports no loss.
                std::atomic<bool> stopping_{false};

                /// @brief Set by the writer so the reader reports WriteStalled.
                std::atomic<bool> write_stalled_{false};

                /// @brief Start of the writer's current socket write, in clock ticks; 0 in none.
                std::atomic<std::chrono::steady_clock::rep> write_began_ticks_{0};

                /// @brief Bytes written to the socket.
                std::atomic<std::uint64_t> bytes_sent_{0};

                /// @brief Bytes read from the socket.
                std::atomic<std::uint64_t> bytes_received_{0};
        };

    } // namespace Distributed
} // namespace SushiRuntime
