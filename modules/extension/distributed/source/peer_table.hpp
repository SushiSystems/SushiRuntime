/**************************************************************************/
/* peer_table.hpp                                                         */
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
 * @file peer_table.hpp
 * @brief Declares PeerTable, which holds a TCP transport's connections and relays their events.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include "peer_connection.hpp"
#include "proved_link.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Holds a transport's connections by PeerID and relays their events.
         *
         * One mutex guards the table. It is held for a lookup or an update only, never across an
         * event, a socket call, a join or a call into a connection's outbox.
         */
        class PeerTable final : public TransportEvents
        {
            public:
                /** @brief Builds an empty table whose connections take @p options. */
                explicit PeerTable(const PeerConnectionOptions& options);

                /** @brief Destroys the table. @pre stop_all() was called, or no peer opened. */
                ~PeerTable() = default;

                PeerTable(const PeerTable&) = delete;
                PeerTable& operator=(const PeerTable&) = delete;
                PeerTable(PeerTable&&) = delete;
                PeerTable& operator=(PeerTable&&) = delete;

                /**
                 * @brief Names the receiver every event is relayed to.
                 * @param receiver Outlives stop_all(); set before the first open().
                 */
                void set_receiver(TransportEvents& receiver) noexcept;

                /**
                 * @brief Gives a proved connection the next id and starts its two threads.
                 * @return False once shut() was called; the connection is then closed.
                 */
                bool open(ProvedLink link);

                /** @brief Returns the open connection of a peer, or null. */
                [[nodiscard]] std::shared_ptr<PeerConnection> find(PeerID peer) const;

                /** @brief Returns the number of connections that have reported no loss. */
                [[nodiscard]] std::size_t open_count() const;

                /**
                 * @brief Joins and destroys every connection whose threads have ended.
                 * @pre The caller is the transport's service thread.
                 */
                void reap_finished();

                /**
                 * @brief Joins and destroys every connection whose loss was reported.
                 *
                 * Blocks until each on_peer_lost() in progress has returned.
                 * @pre The caller is the transport's service thread.
                 */
                void join_lost();

                /** @brief Refuses every later open() and wakes the waits below. */
                void shut() noexcept;

                /** @brief Returns whether shut() was called. */
                [[nodiscard]] bool is_shut() const;

                /**
                 * @brief Waits for a time, or for shut().
                 * @return True when the table is shut.
                 */
                [[nodiscard]] bool wait_shut_for(std::chrono::milliseconds time);

                /**
                 * @brief Waits until no connection is open, or for shut().
                 * @return True when the table is shut.
                 */
                [[nodiscard]] bool wait_until_no_peer();

                /**
                 * @brief Stops every connection, with no on_peer_lost().
                 * @pre shut() was called and the service thread has ended.
                 */
                void stop_all() noexcept;

                /** @brief Returns the bytes of every connection the table has held. */
                [[nodiscard]] TransportStatistics totals() const noexcept;

                /** @brief Relays the event. */
                void on_peer_connected(PeerID peer, const PeerDescription& info) override;

                /** @brief Relays the frame. */
                void on_frame(PeerID peer, MessageType type, std::uint8_t flags,
                              SushiRuntime::span<const std::byte> payload) override;

                /** @brief Marks the peer closed, so sends return UnknownPeer, then relays. */
                void on_peer_lost(PeerID peer, const PeerLoss& loss) override;

                /** @brief Relays the event, which the ConnectionOpener makes. */
                void on_peer_refused(const PeerRefusal& refusal) override;

                /** @brief Relays the event, which TCPConnector makes. */
                void on_connect_abandoned(const std::string& cause) override;

            private:
                /** @brief Holds one connection and whether it has reported no loss yet. */
                struct Entry
                {
                    std::shared_ptr<PeerConnection> connection; /**< The connection. */
                    bool is_open = true; /**< Cleared when on_peer_lost() begins. */
                };

                /** @brief Returns whether both threads of an entry's connection have ended. */
                static bool is_finished(const Entry& entry) noexcept;

                /** @brief Returns whether an entry's connection has reported its loss. */
                static bool is_lost(const Entry& entry) noexcept;

                /**
                 * @brief Removes the first connection a test accepts, or returns null.
                 *
                 * The caller stops what it gets. The byte counts move to retired_ here; a
                 * connection taken by is_lost may still add a few bytes afterwards.
                 */
                std::shared_ptr<PeerConnection> take(bool (*is_due)(const Entry&) noexcept);

                /// @brief The settings every connection takes.
                PeerConnectionOptions options_;

                /// @brief Receives the relayed events.
                TransportEvents* receiver_ = nullptr;

                /// @brief The id the next connection gets; ids start at 1.
                std::atomic<std::uint32_t> next_peer_{1};

                /// @brief Guards every member below.
                mutable std::mutex mutex_;

                /// @brief Wakes the waits on a loss, a reap and shut().
                std::condition_variable wake_;

                /// @brief The connections by PeerID::value.
                std::unordered_map<std::uint32_t, Entry> peers_;

                /// @brief Counts the entries whose is_open is set.
                std::size_t open_peers_ = 0;

                /// @brief Sums the bytes of the connections that left the table.
                TransportStatistics retired_;

                /// @brief Set by shut().
                bool is_shut_ = false;
        };
    } // namespace Distributed
} // namespace SushiRuntime
