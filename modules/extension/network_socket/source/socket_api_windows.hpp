/**************************************************************************/
/* socket_api_windows.hpp                                                 */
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
 * @file socket_api_windows.hpp
 * @brief Includes Winsock and gives its types and flags the names both platforms share.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#pragma once

#if defined(_WIN32)

#include <winsock2.h>
#include <ws2tcpip.h>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace Detail
        {
            /** @brief Names an OS socket. */
            using SystemSocket = SOCKET;

            /** @brief Counts the bytes of an address or of an option. */
            using SystemLength = int;

            /** @brief Asks for one socket in a wait on many. */
            using PollEntry = WSAPOLLFD;

            /** @brief Asks a wait on many for bytes or a connection; urgent data does not count. */
            inline constexpr short K_READABLE_EVENTS = POLLRDNORM;

            /** @brief Holds the flags of every send(). */
            inline constexpr int K_SEND_FLAGS = 0;

            /** @brief Ends both directions in a shutdown(). */
            inline constexpr int K_BOTH_DIRECTIONS = SD_BOTH;
        } // namespace Detail
    } // namespace Distributed
} // namespace SushiRuntime

#endif // defined(_WIN32)
