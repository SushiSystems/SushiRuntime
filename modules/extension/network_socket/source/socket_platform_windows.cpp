/**************************************************************************/
/* socket_platform_windows.cpp                                            */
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
 * @file socket_platform_windows.cpp
 * @brief Defines what Winsock does in its own way.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#include "socket_platform.hpp"

#if defined(_WIN32)

#include <SushiRuntime/network_socket/socket_option.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>

#include "wait_limit.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        std::string describe_os_error(int os_error)
        {
            constexpr DWORD K_FLAGS = FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS;
            constexpr DWORD K_ENGLISH = MAKELANGID(LANG_ENGLISH, SUBLANG_ENGLISH_US);

            char buffer[512];
            const DWORD code = static_cast<DWORD>(os_error);
            DWORD length = ::FormatMessageA(K_FLAGS, nullptr, code, K_ENGLISH, buffer,
                                            sizeof(buffer), nullptr);
            if (length == 0)
                length = ::FormatMessageA(K_FLAGS, nullptr, code, 0, buffer, sizeof(buffer),
                                          nullptr);
            if (length == 0)
                return "unknown error";

            // FormatMessage ends its text with a full stop and a line break.
            while (length > 0 && (buffer[length - 1] == '\r' || buffer[length - 1] == '\n' ||
                                  buffer[length - 1] == '.' || buffer[length - 1] == ' '))
                --length;
            return std::string(buffer, length);
        }

        namespace Detail
        {
            int last_error() noexcept
            {
                return ::WSAGetLastError();
            }

            std::string describe_lookup_error(int error)
            {
                return describe_os_error(error);
            }

            std::optional<FailedCall> start_sockets() noexcept
            {
                static const int os_error = []() noexcept
                {
                    WSADATA data;
                    return ::WSAStartup(MAKEWORD(2, 2), &data);
                }();
                if (os_error != 0)
                    return FailedCall{"WSAStartup", os_error};
                return std::nullopt;
            }

            std::optional<FailedCall> prepare_socket(SystemSocket socket) noexcept
            {
                u_long enabled = 1;
                if (::ioctlsocket(socket, FIONBIO, &enabled) != 0)
                    return FailedCall{"ioctlsocket", last_error()};
                return std::nullopt;
            }

            std::optional<FailedCall> claim_port(SystemSocket socket) noexcept
            {
                const int os_error =
                    set_socket_option(to_handle(socket), SOL_SOCKET, SO_EXCLUSIVEADDRUSE, 1);
                if (os_error != 0)
                    return FailedCall{"setsockopt(SO_EXCLUSIVEADDRUSE)", os_error};
                return std::nullopt;
            }

            bool is_connecting(int os_error) noexcept
            {
                return os_error == WSAEWOULDBLOCK;
            }

            bool is_client_gone(int os_error) noexcept
            {
                return os_error == WSAEWOULDBLOCK || os_error == WSAECONNRESET;
            }

            SystemOutcome judge_transfer(int os_error) noexcept
            {
                switch (os_error)
                {
                    case WSAEWOULDBLOCK:
                        return SystemOutcome::NotReady;
                    case WSAECONNRESET:
                    case WSAECONNABORTED:
                    case WSAESHUTDOWN:
                    case WSAENOTCONN:
                    case WSAENETRESET:
                        return SystemOutcome::PeerGone;
                    default:
                        return SystemOutcome::Failed;
                }
            }

            SystemStep wait_ready(SystemSocket socket, Readiness readiness,
                                  std::chrono::milliseconds timeout) noexcept
            {
                fd_set watched;
                FD_ZERO(&watched);
                FD_SET(socket, &watched);
                // A connect that fails is reported among the exceptions, as urgent data is.
                fd_set refused = watched;

                const int wait = to_poll_time(timeout);
                timeval limit;
                limit.tv_sec = wait / 1000;
                limit.tv_usec = (wait % 1000) * 1000;

                const int count = ::select(
                    0, readiness == Readiness::Readable ? &watched : nullptr,
                    readiness == Readiness::Readable ? nullptr : &watched,
                    readiness == Readiness::Connected ? &refused : nullptr,
                    wait < 0 ? nullptr : &limit);
                if (count == SOCKET_ERROR)
                    return SystemStep{SystemOutcome::Failed, last_error()};
                return SystemStep{count == 0 ? SystemOutcome::NotReady : SystemOutcome::Done};
            }

            SystemStep wait_any(SushiRuntime::span<PollEntry> entries,
                                std::chrono::milliseconds timeout) noexcept
            {
                const int count = ::WSAPoll(entries.data(), static_cast<ULONG>(entries.size()),
                                            to_poll_time(timeout));
                if (count == SOCKET_ERROR)
                    return SystemStep{SystemOutcome::Failed, last_error()};
                return SystemStep{count == 0 ? SystemOutcome::NotReady : SystemOutcome::Done};
            }

            void close_socket(SystemSocket socket) noexcept
            {
                (void)::closesocket(socket);
            }
        } // namespace Detail
    } // namespace Distributed
} // namespace SushiRuntime

#endif // defined(_WIN32)
