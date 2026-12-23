/**************************************************************************/
/* socket_platform_posix.cpp                                              */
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
 * @file socket_platform_posix.cpp
 * @brief Defines what the POSIX sockets do in their own way.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#include "socket_platform.hpp"

#if !defined(_WIN32)

#include <cerrno>
#include <fcntl.h>
#include <string.h>
#include <unistd.h>

#include <SushiRuntime/network_socket/socket_option.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>

#include "wait_limit.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Picks the text of the XSI strerror_r, which returns a status. */
            [[maybe_unused]] const char* error_text(int status, const char* buffer) noexcept
            {
                return status == 0 ? buffer : "unknown error";
            }

            /** @brief Picks the text of the GNU strerror_r, which returns the text itself. */
            [[maybe_unused]] const char* error_text(const char* text, const char*) noexcept
            {
                return text != nullptr ? text : "unknown error";
            }

            /** @brief Adds a flag to one of a descriptor's two sets; returns whether it took. */
            bool add_flag(int descriptor, int read_flags, int write_flags, int flag) noexcept
            {
                const int flags = ::fcntl(descriptor, read_flags, 0);
                return flags >= 0 && ::fcntl(descriptor, write_flags, flags | flag) >= 0;
            }
        } // namespace

        std::string describe_os_error(int os_error)
        {
            char buffer[256] = "";
            return error_text(::strerror_r(os_error, buffer, sizeof(buffer)), buffer);
        }

        namespace Detail
        {
            int last_error() noexcept
            {
                return errno;
            }

            std::string describe_lookup_error(int error)
            {
                return error == EAI_SYSTEM ? describe_os_error(errno) : ::gai_strerror(error);
            }

            std::optional<FailedCall> start_sockets() noexcept
            {
                return std::nullopt;
            }

            std::optional<FailedCall> prepare_socket(SystemSocket socket) noexcept
            {
                if (!add_flag(socket, F_GETFL, F_SETFL, O_NONBLOCK))
                    return FailedCall{"fcntl(O_NONBLOCK)", last_error()};
                if (!add_flag(socket, F_GETFD, F_SETFD, FD_CLOEXEC))
                    return FailedCall{"fcntl(FD_CLOEXEC)", last_error()};
#if defined(SO_NOSIGPIPE)
                const int os_error =
                    set_socket_option(to_handle(socket), SOL_SOCKET, SO_NOSIGPIPE, 1);
                if (os_error != 0)
                    return FailedCall{"setsockopt(SO_NOSIGPIPE)", os_error};
#endif
                return std::nullopt;
            }

            std::optional<FailedCall> claim_port(SystemSocket socket) noexcept
            {
                const int os_error =
                    set_socket_option(to_handle(socket), SOL_SOCKET, SO_REUSEADDR, 1);
                if (os_error != 0)
                    return FailedCall{"setsockopt(SO_REUSEADDR)", os_error};
                return std::nullopt;
            }

            bool is_connecting(int os_error) noexcept
            {
                return os_error == EINPROGRESS || os_error == EINTR;
            }

            bool is_client_gone(int os_error) noexcept
            {
                return os_error == EAGAIN || os_error == EWOULDBLOCK || os_error == ECONNABORTED ||
                       os_error == EINTR;
            }

            SystemOutcome judge_transfer(int os_error) noexcept
            {
                if (os_error == EAGAIN || os_error == EWOULDBLOCK || os_error == EINTR)
                    return SystemOutcome::NotReady;
                if (os_error == EPIPE || os_error == ECONNRESET || os_error == ECONNABORTED ||
                    os_error == ENOTCONN)
                    return SystemOutcome::PeerGone;
                return SystemOutcome::Failed;
            }

            SystemStep wait_ready(SystemSocket socket, Readiness readiness,
                                  std::chrono::milliseconds timeout) noexcept
            {
                PollEntry entry{};
                entry.fd = socket;
                entry.events = readiness == Readiness::Readable ? K_READABLE_EVENTS : POLLOUT;
                return wait_any({&entry, 1}, timeout);
            }

            SystemStep wait_any(SushiRuntime::span<PollEntry> entries,
                                std::chrono::milliseconds timeout) noexcept
            {
                const WaitLimit limit(timeout);
                for (;;)
                {
                    const int count = ::poll(entries.data(), static_cast<nfds_t>(entries.size()),
                                             to_poll_time(limit.left()));
                    if (count > 0)
                        return SystemStep();
                    if (count == 0)
                        return SystemStep{SystemOutcome::NotReady};
                    // A signal ends one poll() and not the wait.
                    if (errno != EINTR)
                        return SystemStep{SystemOutcome::Failed, errno};
                }
            }

            void close_socket(SystemSocket socket) noexcept
            {
                (void)::close(socket);
            }
        } // namespace Detail
    } // namespace Distributed
} // namespace SushiRuntime

#endif // !defined(_WIN32)
