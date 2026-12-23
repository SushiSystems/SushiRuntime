/**************************************************************************/
/* send_delay.hpp                                                         */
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
 * @file send_delay.hpp
 * @brief Declares disable_send_delay(), which every new connection goes through.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#pragma once

#include <string>

#include <SushiRuntime/network_socket/native_socket_handle.hpp>
#include <SushiRuntime/network_socket/socket_option.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace Detail
        {
            /**
             * @brief Has the OS send each write at once (TCP_NODELAY); logs one WARN when it refuses.
             * @param peer Names the connection in the line: its other end, or who accepted it.
             */
            void disable_send_delay(NativeSocketHandle connection,
                                    const SocketOptionSetter& set_option, const std::string& peer);
        } // namespace Detail
    } // namespace Distributed
} // namespace SushiRuntime
