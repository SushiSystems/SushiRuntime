/**************************************************************************/
/* unproved_links.hpp                                                     */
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
 * @file unproved_links.hpp
 * @brief Declares UnprovedLinks, the connections of a master that have proved nothing yet.
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/network_socket/native_socket_handle.hpp>
#include <SushiRuntime/network_socket/socket.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include "proved_link.hpp"
#include "unproved_link.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Runs the handshakes of a master's new connections, all on the caller's thread.
         *
         * The set has a fixed number of places. A connection that arrives at a full set takes the
         * place of the oldest one of the address that holds the most.
         */
        class UnprovedLinks final
        {
            public:
                /**
                 * @brief Builds an empty set.
                 * @param places The most connections it holds; above 0.
                 * @param limit The time each connection has to prove the secret.
                 * @param secret Outlives the set.
                 * @param events Hears of every connection refused; outlives the set.
                 */
                UnprovedLinks(std::size_t places, std::chrono::milliseconds limit,
                              SushiRuntime::span<const std::uint8_t> secret,
                              TransportEvents& events);

                /** @brief Starts the handshake of a connection that arrived at @p now_ns. */
                void add(Socket socket, std::uint64_t now_ns);

                /** @brief Appends the socket of every connection, the oldest first. */
                void append_handles(std::vector<NativeSocketHandle>& handles) const;

                /**
                 * @brief Moves on each connection with bytes to read and ends each past its limit.
                 * @param ready Its entry i says whether connection i of append_handles() has any;
                 *        a missing entry means none.
                 * @return The connections whose other end has proved the secret.
                 */
                [[nodiscard]] std::vector<ProvedLink> advance(const std::vector<bool>& ready,
                                                              std::uint64_t now_ns);

            private:
                /** @brief Ends one connection of a full set for a newcomer from @p address. */
                void give_up_place(const std::string& address);

                /** @brief Reports a refusal; an exception of the receiver ends there. */
                void report(const PeerRefusal& refusal) noexcept;

                /// @brief The most connections the set holds.
                std::size_t places_;

                /// @brief The time each connection has.
                std::chrono::milliseconds limit_;

                /// @brief The secret both ends prove.
                SushiRuntime::span<const std::uint8_t> secret_;

                /// @brief Hears of the refusals.
                TransportEvents& events_;

                /// @brief The connections, the oldest first.
                std::vector<UnprovedLink> links_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
