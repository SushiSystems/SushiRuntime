/**************************************************************************/
/* loopback_link.hpp                                                      */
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
 * @file loopback_link.hpp
 * @brief Declares LoopbackLink, two connected sockets on this machine, and the limits of a wait.
 * @see tests/extension/network_socket/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <chrono>

#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/network_socket/listener.hpp>
#include <SushiRuntime/network_socket/socket.hpp>
#include <SushiRuntime/network_socket/socket_option.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>

namespace SushiRuntime::Distributed::Testing
{
    /** @brief Bounds the wait for an event that loopback delivers at once. */
    inline constexpr std::chrono::milliseconds K_EVENT_LIMIT{10000};

    /** @brief Holds the wait given to a call that the test expects to time out. */
    inline constexpr std::chrono::milliseconds K_SHORT_WAIT{20};

    /** @brief Names the address the IPv4 tests bind. */
    inline constexpr const char* K_IPV4_LOOPBACK = "127.0.0.1";

    /** @brief Names the address the IPv6 tests bind. */
    inline constexpr const char* K_IPV6_LOOPBACK = "::1";

    /** @brief Holds the OS error refuse_option() reports. */
    inline constexpr int K_REFUSED_OPTION = 4242;

    /** @brief Refuses every option with K_REFUSED_OPTION, as an OS that cannot set it would. */
    inline int refuse_option(NativeSocketHandle /*handle*/, int /*level*/, int /*name*/,
                             int /*value*/)
    {
        return K_REFUSED_OPTION;
    }

    /** @brief Holds the two ends of one connection. */
    struct LoopbackLink
    {
        Socket client; /**< The connecting end. */
        Socket server; /**< The accepted end. */
    };

    /**
     * @brief Connects a client to @p remote and accepts the other end from @p listener.
     * @return The first failure, or an Ok result.
     */
    inline SocketResult open_link(Listener& listener, const Endpoint& remote, LoopbackLink& link)
    {
        const SocketResult connected = link.client.connect(remote, K_EVENT_LIMIT);
        if (!connected.is_ok())
            return connected;
        return listener.accept(link.server, K_EVENT_LIMIT);
    }
} // namespace SushiRuntime::Distributed::Testing
