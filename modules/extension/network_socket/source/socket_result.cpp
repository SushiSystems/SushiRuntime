/**************************************************************************/
/* socket_result.cpp                                                      */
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
 * @file socket_result.cpp
 * @brief Defines describe(), the words for a SocketResult.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#include <SushiRuntime/network_socket/socket_result.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        std::string describe(const SocketResult& result)
        {
            std::string text(result.operation);
            if (!result.address.empty())
                text.append(text.empty() ? "" : " ").append(result.address);
            text.append(text.empty() ? "" : ": ").append(result.cause);
            if (result.os_error != 0)
                text.append(" (os error ").append(std::to_string(result.os_error)).append(")");
            return text;
        }
    } // namespace Distributed
} // namespace SushiRuntime
