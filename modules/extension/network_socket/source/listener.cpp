/**************************************************************************/
/* listener.cpp                                                           */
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
 * @file listener.cpp
 * @brief Defines Listener: binding one address and accepting its connections.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#include <SushiRuntime/network_socket/listener.hpp>

#include <algorithm>
#include <optional>
#include <string>

#include "send_delay.hpp"
#include "socket_address.hpp"
#include "socket_failure.hpp"
#include "socket_platform.hpp"
#include "wait_limit.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            using Detail::FailedCall;

            /** @brief Binds a socket to one address and listens; an IPv6 one takes IPv6 only. */
            std::optional<FailedCall> bind_and_listen(NativeSocketHandle handle,
                                                      const addrinfo& address,
                                                      int backlog) noexcept
            {
                const Detail::SystemSocket socket = Detail::to_system(handle);
                if (const std::optional<FailedCall> refused = Detail::claim_port(socket))
                    return refused;
                if (address.ai_family == AF_INET6)
                {
                    const int os_error = set_socket_option(handle, IPPROTO_IPV6, IPV6_V6ONLY, 1);
                    if (os_error != 0)
                        return FailedCall{"setsockopt(IPV6_V6ONLY)", os_error};
                }
                if (::bind(socket, address.ai_addr,
                           static_cast<Detail::SystemLength>(address.ai_addrlen)) != 0)
                    return FailedCall{"bind", Detail::last_error()};
                if (::listen(socket, backlog) != 0)
                    return FailedCall{"listen", Detail::last_error()};
                return std::nullopt;
            }
        } // namespace

        SocketResult Listener::listen(const Endpoint& bind_address, int backlog)
        {
            if (is_open() || bind_address.host.empty())
                return Detail::socket_failure(SocketStatus::InvalidArgument, "bind", 0,
                                              is_open() ? "the listener is already open"
                                                        : "the bind address has no host",
                                              bind_address.to_string());

            const Detail::AddressList addresses(bind_address);
            return addresses.try_each([&](const addrinfo& address, const std::string& name)
            {
                Listener candidate;
                std::optional<FailedCall> refused = Detail::open_socket(address, candidate.handle_);
                if (!refused)
                    refused = bind_and_listen(candidate.handle_, address, std::max(backlog, 1));
                if (!refused)
                    refused = Detail::read_local_endpoint(candidate.handle_, candidate.local_);
                if (refused)
                    return Detail::socket_failure(*refused, name);

                *this = std::move(candidate);
                return SocketResult();
            });
        }

        SocketResult Listener::accept(Socket& accepted, std::chrono::milliseconds timeout,
                                      const SocketOptionSetter& set_option)
        {
            const Detail::SystemSocket listening = Detail::to_system(handle_);
            const Detail::WaitLimit limit(timeout);
            for (;;)
            {
                const Detail::SystemStep waited =
                    Detail::wait_ready(listening, Detail::Readiness::Readable, limit.left());
                if (waited.outcome != Detail::SystemOutcome::Done)
                    return Detail::socket_failure(waited, "accept", local_.to_string());

                Socket connection(Detail::to_handle(::accept(listening, nullptr, nullptr)));
                if (!connection.is_open())
                {
                    const int os_error = Detail::last_error();
                    // A client that left between the wait and the call leaves the queue served.
                    if (Detail::is_client_gone(os_error))
                        continue;
                    return Detail::socket_failure(FailedCall{"accept", os_error},
                                                  local_.to_string());
                }

                const NativeSocketHandle handle = connection.native_handle();
                if (const std::optional<FailedCall> refused =
                        Detail::prepare_socket(Detail::to_system(handle)))
                    return Detail::socket_failure(*refused, local_.to_string());

                Detail::disable_send_delay(handle, set_option, "a client of " + local_.to_string());
                accepted = std::move(connection);
                return SocketResult();
            }
        }

        void Listener::close() noexcept
        {
            if (is_open())
                Detail::close_socket(Detail::to_system(handle_));
            handle_ = K_INVALID_SOCKET_HANDLE;
        }
    } // namespace Distributed
} // namespace SushiRuntime
