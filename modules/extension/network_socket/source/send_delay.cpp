/**************************************************************************/
/* send_delay.cpp                                                         */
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
 * @file send_delay.cpp
 * @brief Defines disable_send_delay().
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#include "send_delay.hpp"

#include <SushiRuntime/log/logger.hpp>

#include <SushiRuntime/network_socket/network_socket_log_category.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>

#include "socket_platform.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace Detail
        {
            void disable_send_delay(NativeSocketHandle connection,
                                    const SocketOptionSetter& set_option, const std::string& peer)
            {
                const int os_error = set_option(connection, IPPROTO_TCP, TCP_NODELAY, 1);
                if (os_error == 0)
                    return;
                SR_LOG_WARN(K_NETWORK_SOCKET_LOG_CATEGORY,
                            "TCP_NODELAY could not be set on the connection with {}: {} (os error "
                            "{}); frames wait for Nagle's delay on this connection.",
                            peer, describe_os_error(os_error), os_error);
            }
        } // namespace Detail
    } // namespace Distributed
} // namespace SushiRuntime
