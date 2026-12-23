/**************************************************************************/
/* native_socket_handle.hpp                                               */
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
 * @file native_socket_handle.hpp
 * @brief Declares NativeSocketHandle, the one form an OS socket has on every platform.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#pragma once

#include <cstdint>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Holds an OS socket: a descriptor on POSIX, a SOCKET value on Windows. */
        using NativeSocketHandle = std::intptr_t;

        /** @brief Holds the handle of a socket that is not open, on every platform. */
        inline constexpr NativeSocketHandle K_INVALID_SOCKET_HANDLE = -1;
    } // namespace Distributed
} // namespace SushiRuntime
