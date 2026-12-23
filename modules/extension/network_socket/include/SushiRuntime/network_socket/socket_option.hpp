/**************************************************************************/
/* socket_option.hpp                                                      */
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
 * @file socket_option.hpp
 * @brief Declares SocketOptionSetter, the seam between a connection and the OS call for an option.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#pragma once

#include <functional>

#include <SushiRuntime/core/export.hpp>

#include <SushiRuntime/network_socket/native_socket_handle.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Sets one integer option on an open socket.
         *
         * The first parameter is the socket the option applies to, then the protocol level of
         * the option (IPPROTO_TCP), the option (TCP_NODELAY) and the integer it is set to.
         * @return 0 when the OS took the option, else the errno or WSAGetLastError() value.
         */
        using SocketOptionSetter = std::function<int(NativeSocketHandle handle, int level,
                                                     int name, int value)>;

        /**
         * @brief Sets one integer option through the OS; the default of every SocketOptionSetter.
         * @return 0 when the OS took the option, else the errno or WSAGetLastError() value.
         */
        [[nodiscard]] SUSHIRUNTIME_API int set_socket_option(NativeSocketHandle handle, int level,
                                                              int name, int value) noexcept;
    } // namespace Distributed
} // namespace SushiRuntime
