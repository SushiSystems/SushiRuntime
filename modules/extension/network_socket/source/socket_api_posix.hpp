/**************************************************************************/
/* socket_api_posix.hpp                                                   */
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
 * @file socket_api_posix.hpp
 * @brief Includes the POSIX socket headers and gives their types and flags the shared names.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#pragma once

#if !defined(_WIN32)

#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <poll.h>
#include <sys/socket.h>
#include <sys/types.h>

#if !defined(MSG_NOSIGNAL) && !defined(SO_NOSIGPIPE)
    #error "Neither MSG_NOSIGNAL nor SO_NOSIGPIPE exists here; a write could raise SIGPIPE."
#endif

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace Detail
        {
            /** @brief Names an OS socket. */
            using SystemSocket = int;

            /** @brief Counts the bytes of an address or of an option. */
            using SystemLength = socklen_t;

            /** @brief Asks for one socket in a wait on many. */
            using PollEntry = pollfd;

            /** @brief Asks a wait on many for bytes or a connection; urgent data does not count. */
            inline constexpr short K_READABLE_EVENTS = POLLIN;

#if defined(MSG_NOSIGNAL)
            /** @brief Holds the flags of every send(): it returns EPIPE and raises no SIGPIPE. */
            inline constexpr int K_SEND_FLAGS = MSG_NOSIGNAL;
#else
            /** @brief Holds the flags of every send(); prepare_socket() keeps the signal away. */
            inline constexpr int K_SEND_FLAGS = 0;
#endif

            /** @brief Ends both directions in a shutdown(). */
            inline constexpr int K_BOTH_DIRECTIONS = SHUT_RDWR;
        } // namespace Detail
    } // namespace Distributed
} // namespace SushiRuntime

#endif // !defined(_WIN32)
