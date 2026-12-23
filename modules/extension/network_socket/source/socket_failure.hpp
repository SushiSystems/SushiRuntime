/**************************************************************************/
/* socket_failure.hpp                                                     */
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
 * @file socket_failure.hpp
 * @brief Declares the builders of each SocketResult that is not Ok.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#pragma once

#include <string>

#include <SushiRuntime/network_socket/socket_result.hpp>

#include "socket_platform.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace Detail
        {
            /**
             * @brief Builds a result whose cause is given as text.
             * @param operation A string literal.
             */
            [[nodiscard]] SocketResult socket_failure(SocketStatus status, const char* operation,
                                                      int os_error, std::string cause,
                                                      std::string address = std::string());

            /** @brief Builds the result of a series of calls that one call ended. */
            [[nodiscard]] SocketResult socket_failure(const FailedCall& failed,
                                                      std::string address = std::string());

            /**
             * @brief Builds the result of a call or a wait whose outcome is not Done.
             * @param operation A string literal that names what the caller was doing.
             */
            [[nodiscard]] SocketResult socket_failure(const SystemStep& step,
                                                      const char* operation,
                                                      std::string address = std::string());
        } // namespace Detail
    } // namespace Distributed
} // namespace SushiRuntime
