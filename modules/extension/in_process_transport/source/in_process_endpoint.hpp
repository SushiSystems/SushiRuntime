/**************************************************************************/
/* in_process_endpoint.hpp                                                */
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
 * @file in_process_endpoint.hpp
 * @brief Declares InProcessEndpoint: one end of a fabric, its connections and their pump.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <deque>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/frame_transport/guarded_events.hpp>

#include <SushiRuntime/in_process_transport/transport_drive.hpp>

#include "in_process_link.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        class FrameFaults;

        /**
         * @brief Holds an endpoint's connections and its inbox, and the pump that serves both.
         *
         * One mutex guards the inbox, the connection table and the wake flag. It is never held
         * across an event, a fault policy, an outbox call or a call into another endpoint. The
         * members the pump calls run inside a round of the drive.
         */
        class InProcessEndpoint final : public LinkReceiver,
                                        public std::enable_shared_from_this<InProcessEndpoint>
        {
            public:
                /**
                 * @brief Builds an endpoint that is not open.
                 * @param drive Runs the pump rounds; not null.
                 */
                InProcessEndpoint(std::shared_ptr<FrameFaults> faults, LinkSide side,
                                  std::size_t control_queue_frames,
                                  std::unique_ptr<TransportDrive> drive);

                InProcessEndpoint(const InProcessEndpoint&) = delete;
                InProcessEndpoint& operator=(const InProcessEndpoint&) = delete;
                InProcessEndpoint(InProcessEndpoint&&) = delete;
                InProcessEndpoint& operator=(InProcessEndpoint&&) = delete;

                /**
                 * @brief Starts the drive and asks for the first round; called once.
                 * @param events Outlives close().
                 * @param after_round Runs at the end of each round; may be empty.
                 * @return Nothing, or why the drive did not start.
                 */
                [[nodiscard]] Result<void> open(TransportEvents& events,
                                                TransportDrive::Round after_round);

                /** @brief Stops the drive, then ends every connection with no on_peer_lost(). */
                void close() noexcept;

                /** @brief Queues a control frame for a peer. */
                [[nodiscard]] SendStatus send(PeerID peer, MessageType type,
                                              SushiRuntime::span<const std::byte> payload);

                /** @brief Adds a stream for a peer; destroys the source of a peer it has not. */
                [[nodiscard]] SendStatus send_stream(PeerID peer,
                                                     std::unique_ptr<FrameSource> source);

                /** @brief Closes a peer's outbox; the pump then reports ClosedLocally. */
                void close_peer(PeerID peer) noexcept;

                /** @brief Returns the payload bytes moved, plus 12 per frame. */
                [[nodiscard]] TransportStatistics statistics() const noexcept;

                /** @brief Puts an entry in the inbox while the endpoint is open. */
                void take(Inbound&& item) override;

                /** @brief Asks the drive for one round, one waiting at a time. */
                void wake() override;

                /** @brief Asks the drive for a round once now() reaches a time. */
                void wake_at(std::uint64_t at_ns);

                /** @brief Returns the drive's reading, in nanoseconds. */
                [[nodiscard]] std::uint64_t now() const noexcept;

                /** @brief Returns whether a connection is open. @pre The caller is the pump. */
                [[nodiscard]] bool has_connection() const noexcept;

                /**
                 * @brief Connects to a master's endpoint and makes on_peer_connected().
                 * @return False when the master is not open.
                 * @pre The caller is the pump of a worker endpoint.
                 */
                [[nodiscard]] bool connect_to(InProcessEndpoint& master, std::size_t worker_index);

                /** @brief Makes on_connect_abandoned(). @pre The caller is the pump. */
                void abandon(const std::string& cause);

            private:
                struct Connection;

                /** @brief Admits a worker's connection; returns false when not open. */
                [[nodiscard]] bool accept(const std::shared_ptr<InProcessLink>& link);

                /** @brief Delivers the inbox, moves outbound frames, then runs after_round_. */
                void run_round();

                /** @brief Delivers one inbox entry as an event. */
                void deliver(Inbound& item);

                /** @brief Counts a frame out of the backlog; wakes a sender that waited for it. */
                void release_backlog(InProcessLink& link) const;

                /** @brief Makes on_peer_connected(); a throw ends the connection. */
                void announce(const std::shared_ptr<Connection>& connection);

                /**
                 * @brief Removes a connection and makes on_peer_lost().
                 * @param tells_other False when the other end already knows the connection ended.
                 */
                void lose(const std::shared_ptr<Connection>& connection, const PeerLoss& loss,
                          bool tells_other);

                /**
                 * @brief Tells the other side, once, that the connection ended.
                 *
                 * A cut link carries no such word, as a half-open TCP link carries none.
                 */
                void tell_lost(const std::shared_ptr<InProcessLink>& link, const char* text) const;

                /**
                 * @brief Moves at most one frame of each connection towards its other end.
                 *
                 * A control frame goes first; a stream is asked for a frame only while the other
                 * end's window has room. A closed and empty outbox loses its connection here.
                 * @return True when a frame moved, so another round may find more.
                 */
                [[nodiscard]] bool flush_round();

                /**
                 * @brief Returns whether the other side holds a full window of undelivered frames.
                 *
                 * After a true answer the other side wakes this one when it delivers a frame.
                 */
                [[nodiscard]] bool is_window_full(InProcessLink& link) const;

                /** @brief Returns the open connection of a peer, or null. */
                [[nodiscard]] std::shared_ptr<Connection> find(PeerID peer) const;

                /** @brief Returns the name an event gives the other end of a link. */
                [[nodiscard]] std::string peer_name(const InProcessLink& link) const;

                /// @brief Decides what befalls each outbound frame.
                const std::shared_ptr<FrameFaults> faults_;

                /// @brief Which end of its connections the endpoint is.
                const LinkSide side_;

                /// @brief The control queue bound of every connection.
                const std::size_t control_queue_frames_;

                /// @brief Runs the pump rounds; never null.
                const std::unique_ptr<TransportDrive> drive_;

                /// @brief Makes the events; set by open().
                std::optional<GuardedEvents> events_;

                /// @brief Runs at the end of each round; may be empty.
                TransportDrive::Round after_round_;

                /// @brief The id the next connection gets; ids start at 1.
                std::atomic<std::uint32_t> next_peer_{1};

                /// @brief Payload bytes sent, plus 12 per frame.
                std::atomic<std::uint64_t> bytes_sent_{0};

                /// @brief Payload bytes delivered, plus 12 per frame.
                std::atomic<std::uint64_t> bytes_received_{0};

                /// @brief Guards inbox_, table_ and is_round_posted_, and every write of is_open_.
                mutable std::mutex mutex_;

                /// @brief Set between open() and close(); the inbox takes entries only then.
                std::atomic<bool> is_open_{false};

                /// @brief Set while a pump round waits in the drive.
                bool is_round_posted_ = false;

                /// @brief What the other ends sent, in the order it arrived.
                std::deque<Inbound> inbox_;

                /// @brief The open connections by PeerID::value; send() looks a peer up here.
                std::unordered_map<std::uint32_t, std::shared_ptr<Connection>> table_;

                /// @brief The connections whose on_peer_connected() was made; the pump's own.
                std::unordered_map<std::uint32_t, std::shared_ptr<Connection>> announced_;

                /// @brief The connections of one flush_round(); the pump's own.
                std::vector<std::shared_ptr<Connection>> round_;

                /// @brief The frame flush_round() pops into; the pump's own.
                OutboundFrame scratch_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
