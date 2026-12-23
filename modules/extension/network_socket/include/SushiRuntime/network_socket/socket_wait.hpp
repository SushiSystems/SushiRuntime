/**************************************************************************/
/* socket_wait.hpp                                                        */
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
 * @file socket_wait.hpp
 * @brief Declares wait_any_readable(), one wait on a listener and many connections.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#pragma once

#include <chrono>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>

#include <SushiRuntime/network_socket/native_socket_handle.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Waits until one of many sockets has bytes or a connection to take, or has ended.
         * @param handles The sockets, one at least; they stay open during the call.
         * @param ready Receives one entry per handle: whether a read or an accept returns at once.
         * @param timeout Longest wait; a negative one has no limit.
         * @return Ok when at least one entry is set, otherwise Timeout or Failed with none set.
         */
        [[nodiscard]] SUSHIRUNTIME_API SocketResult
        wait_any_readable(SushiRuntime::span<const NativeSocketHandle> handles,
                          std::vector<bool>& ready, std::chrono::milliseconds timeout);
    } // namespace Distributed
} // namespace SushiRuntime
