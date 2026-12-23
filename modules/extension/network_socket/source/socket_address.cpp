/**************************************************************************/
/* socket_address.cpp                                                     */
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
 * @file socket_address.cpp
 * @brief Defines AddressList and the calls that read or use one OS address.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#include "socket_address.hpp"

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <utility>

#include "socket_failure.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace Detail
        {
            namespace
            {
                /** @brief Holds the room for a numeric address with an IPv6 scope, and its end. */
                constexpr std::size_t K_HOST_TEXT_SIZE = 128;

                /** @brief Holds the room for a decimal port and its end. */
                constexpr std::size_t K_PORT_TEXT_SIZE = 8;

                /** @brief Reads an OS address; returns whether the OS could write it as text. */
                bool to_endpoint(const sockaddr* address, SystemLength length, Endpoint& endpoint)
                {
                    char host[K_HOST_TEXT_SIZE];
                    char port[K_PORT_TEXT_SIZE];
                    if (::getnameinfo(address, length, host, sizeof(host), port, sizeof(port),
                                      NI_NUMERICHOST | NI_NUMERICSERV) != 0)
                        return false;

                    endpoint.host = host;
                    endpoint.port = static_cast<std::uint16_t>(std::strtoul(port, nullptr, 10));
                    return true;
                }

                /** @brief Returns an address as `address:port`, or nothing when it has no text. */
                std::string to_name(const addrinfo& address)
                {
                    Endpoint endpoint;
                    if (!to_endpoint(address.ai_addr, static_cast<SystemLength>(address.ai_addrlen),
                                     endpoint))
                        return std::string();
                    return endpoint.to_string();
                }

                /**
                 * @brief Reads one of the two addresses of a socket.
                 * @param query Fills an address and its length, and returns 0 when it did.
                 * @param name Names the call @p query makes.
                 */
                template <typename Query>
                std::optional<FailedCall> read_endpoint(const Query& query, const char* name,
                                                        Endpoint& endpoint)
                {
                    sockaddr_storage address{};
                    SystemLength length = sizeof(address);
                    if (query(reinterpret_cast<sockaddr*>(&address), &length) != 0)
                        return FailedCall{name, last_error()};
                    if (!to_endpoint(reinterpret_cast<const sockaddr*>(&address), length, endpoint))
                        return FailedCall{"getnameinfo", last_error()};
                    return std::nullopt;
                }
            } // namespace

            AddressList::AddressList(const Endpoint& endpoint)
            {
                if (const std::optional<FailedCall> refused = start_sockets())
                {
                    lookup_ = socket_failure(*refused);
                    return;
                }

                addrinfo hints{};
                hints.ai_family = AF_UNSPEC;
                hints.ai_socktype = SOCK_STREAM;
                hints.ai_protocol = IPPROTO_TCP;
                hints.ai_flags = AI_NUMERICSERV;
                const std::string port = std::to_string(endpoint.port);
                const int error = ::getaddrinfo(endpoint.host.c_str(), port.c_str(), &hints, &first_);
                if (first_ != nullptr)
                    return;

                std::string cause = describe_lookup_error(error);
                lookup_ = socket_failure(SocketStatus::ResolveFailed, "getaddrinfo", error,
                                         std::move(cause), endpoint.to_string());
            }

            AddressList::~AddressList()
            {
                if (first_ != nullptr)
                    ::freeaddrinfo(first_);
            }

            SocketResult AddressList::try_each(const Attempt& attempt) const
            {
                SocketResult result = lookup_;
                for (const addrinfo* address = first_; address != nullptr;
                     address = address->ai_next)
                {
                    result = attempt(*address, to_name(*address));
                    if (result.is_ok())
                        break;
                }
                return result;
            }

            std::optional<FailedCall> open_socket(const addrinfo& address,
                                                  NativeSocketHandle& opened) noexcept
            {
                opened = to_handle(
                    ::socket(address.ai_family, address.ai_socktype, address.ai_protocol));
                if (opened == K_INVALID_SOCKET_HANDLE)
                    return FailedCall{"socket", last_error()};
                return prepare_socket(to_system(opened));
            }

            std::optional<FailedCall> read_local_endpoint(NativeSocketHandle socket,
                                                          Endpoint& endpoint)
            {
                return read_endpoint(
                    [socket](sockaddr* address, SystemLength* length)
                    {
                        return ::getsockname(to_system(socket), address, length);
                    },
                    "getsockname", endpoint);
            }

            std::optional<FailedCall> read_peer_endpoint(NativeSocketHandle socket,
                                                         Endpoint& endpoint)
            {
                return read_endpoint(
                    [socket](sockaddr* address, SystemLength* length)
                    {
                        return ::getpeername(to_system(socket), address, length);
                    },
                    "getpeername", endpoint);
            }
        } // namespace Detail
    } // namespace Distributed
} // namespace SushiRuntime
