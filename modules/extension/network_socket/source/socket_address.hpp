/**************************************************************************/
/* socket_address.hpp                                                     */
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
 * @file socket_address.hpp
 * @brief Declares AddressList and what turns an OS address into an Endpoint or a socket.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#pragma once

#include <functional>
#include <optional>
#include <string>

#include <SushiRuntime/transport/endpoint.hpp>

#include <SushiRuntime/network_socket/native_socket_handle.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>

#include "socket_platform.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace Detail
        {
            /** @brief Owns the addresses the OS has for an endpoint, for TCP over IPv4 and IPv6. */
            class AddressList final
            {
                public:
                    /** @brief Tries one address, whose numeric `address:port` is @p name. */
                    using Attempt =
                        std::function<SocketResult(const addrinfo& address, const std::string& name)>;

                    /** @brief Looks the host up. */
                    explicit AddressList(const Endpoint& endpoint);

                    /** @brief Frees the addresses. */
                    ~AddressList();

                    AddressList(const AddressList&) = delete;
                    AddressList& operator=(const AddressList&) = delete;
                    AddressList(AddressList&&) = delete;
                    AddressList& operator=(AddressList&&) = delete;

                    /**
                     * @brief Tries the addresses in the OS's order until one gives Ok.
                     * @return What the last attempt gave, or the failure of the lookup.
                     */
                    [[nodiscard]] SocketResult try_each(const Attempt& attempt) const;

                private:
                    /// @brief The first address, which names the next; nullptr when there is none.
                    addrinfo* first_ = nullptr;

                    /// @brief Why there is no address.
                    SocketResult lookup_;
            };

            /**
             * @brief Opens a non-blocking socket for an address.
             * @param opened Receives the socket, also when a call after its opening failed; the
             *        caller closes it.
             */
            [[nodiscard]] std::optional<FailedCall> open_socket(
                const addrinfo& address, NativeSocketHandle& opened) noexcept;

            /** @brief Reads the numeric address and the port a socket is bound to. */
            [[nodiscard]] std::optional<FailedCall> read_local_endpoint(NativeSocketHandle socket,
                                                                        Endpoint& endpoint);

            /** @brief Reads the numeric address and the port of a connection's other end. */
            [[nodiscard]] std::optional<FailedCall> read_peer_endpoint(NativeSocketHandle socket,
                                                                       Endpoint& endpoint);
        } // namespace Detail
    } // namespace Distributed
} // namespace SushiRuntime
