/**************************************************************************/
/* tcp_acceptor.hpp                                                       */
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
 * @file tcp_acceptor.hpp
 * @brief Declares TCPAcceptor, the ConnectionOpener of a master.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/network_socket/listener.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>

#include <SushiRuntime/distributed/tcp_transport.hpp>

#include "connection_opener.hpp"
#include "proved_link.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        class PeerTable;
        class UnprovedLinks;

        /**
         * @brief Listens on the master's address and takes each worker that proves the secret.
         *
         * The thread in run() waits on the listener and on every unproved connection at once. A
         * worker above the limit of open peers is told REJECT(busy) and gets no PeerID. The same
         * thread joins the connections that have ended.
         */
        class TCPAcceptor final : public ConnectionOpener
        {
            public:
                /** @brief Builds an acceptor for a table that outlives it. */
                TCPAcceptor(TCPMasterOptions options, PeerTable& peers);

                TCPAcceptor(const TCPAcceptor&) = delete;
                TCPAcceptor& operator=(const TCPAcceptor&) = delete;
                TCPAcceptor(TCPAcceptor&&) = delete;
                TCPAcceptor& operator=(TCPAcceptor&&) = delete;

                /** @brief Checks the options, then binds and listens. */
                [[nodiscard]] OpeningResult open() override;

                /** @brief Joins ended connections and runs the handshakes of new ones. */
                void run() override;

                /** @brief Closes the listening socket. */
                void close() noexcept override;

            private:
                /** @brief Returns Ok, or the option no master can listen with. */
                [[nodiscard]] TransportResult check_options() const;

                /** @brief Takes the connection that waits at the listener, if it still does. */
                void take_arrival(UnprovedLinks& unproved);

                /** @brief Logs a call the OS refused and waits before the next. */
                void pause_after(const SocketResult& failure);

                /**
                 * @brief Puts a connection into the table, or refuses it at the limit.
                 * @return False when the table is shut.
                 */
                [[nodiscard]] bool admit(ProvedLink link);

                /** @brief Sends REJECT(busy) to a worker that gets no slot and reports it. */
                void refuse(ProvedLink link, std::size_t open_peers);

                /// @brief The address, the backlog, the secret and the limits.
                TCPMasterOptions options_;

                /// @brief Takes the connections.
                PeerTable& peers_;

                /// @brief The listening socket.
                Listener listener_;

                /// @brief The bound address in words, for the log.
                std::string address_;

                /// @brief Times the handshakes.
                SteadyClock clock_;

                /// @brief Counts the calls the OS refused.
                std::uint64_t failures_ = 0;
        };
    } // namespace Distributed
} // namespace SushiRuntime
