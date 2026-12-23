/**************************************************************************/
/* socket_result.hpp                                                      */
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
 * @file socket_result.hpp
 * @brief Declares SocketResult, how a socket call ended and the words for it.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Names how a socket call ended. */
        enum class SocketStatus : std::uint8_t
        {
            Ok,              /**< The call did all it was asked. */
            Timeout,         /**< Nothing moved for the time the caller gave. */
            Closed,          /**< The peer ended the connection, or an earlier write failed. */
            ResolveFailed,   /**< The host name has no address. */
            InvalidArgument, /**< The caller's argument or the object's state rules the call out. */
            Failed,          /**< The OS refused the call; os_error says why. */
        };

        /** @brief Returns the words describe() uses for a status that has no OS text. */
        [[nodiscard]] constexpr const char* to_text(SocketStatus status) noexcept
        {
            switch (status)
            {
                case SocketStatus::Ok:              return "ok";
                case SocketStatus::Timeout:         return "timed out";
                case SocketStatus::Closed:          return "the peer closed the connection";
                case SocketStatus::ResolveFailed:   return "the host has no address";
                case SocketStatus::InvalidArgument: return "invalid argument";
                case SocketStatus::Failed:          return "failed";
            }
            return "unknown status";
        }

        /** @brief Carries the outcome of one socket call: status, OS error and its text. */
        struct SocketResult
        {
            /** @brief Holds how the call ended. */
            SocketStatus status = SocketStatus::Ok;

            /** @brief Holds the OS error or 0; after ResolveFailed on POSIX a getaddrinfo code. */
            int os_error = 0;

            /** @brief Counts the bytes read_exact() or write_all() moved before it returned. */
            std::size_t transferred = 0;

            /** @brief Names the OS call that ended the operation, as a string literal. */
            const char* operation = "";

            /** @brief Holds the text of os_error, or the module's own words when there is none. */
            std::string cause;

            /** @brief Holds the numeric `address:port` the failing call used, when one was known. */
            std::string address;

            /** @brief Returns whether the call did all it was asked. */
            [[nodiscard]] bool is_ok() const noexcept
            {
                return status == SocketStatus::Ok;
            }
        };

        /** @brief Formats a result as `operation address: cause (os error N)` for a log line. */
        [[nodiscard]] SUSHIRUNTIME_API std::string describe(const SocketResult& result);

        /**
         * @brief Returns the OS text of an error code, in English where the OS has it.
         * @param os_error An errno value on POSIX, a WSAGetLastError() value on Windows.
         */
        [[nodiscard]] SUSHIRUNTIME_API std::string describe_os_error(int os_error);
    } // namespace Distributed
} // namespace SushiRuntime
