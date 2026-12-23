/**************************************************************************/
/* socket_platform.hpp                                                    */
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
 * @file socket_platform.hpp
 * @brief Declares what Winsock and the POSIX sockets do each in its own way.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include <SushiRuntime/core/span.hpp>

#include <SushiRuntime/network_socket/native_socket_handle.hpp>

#include "socket_api_posix.hpp"
#include "socket_api_windows.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace Detail
        {
            /** @brief Names what a wait on one socket is for. */
            enum class Readiness : std::uint8_t
            {
                Readable,  /**< Bytes or a connection can be taken. */
                Writable,  /**< Bytes can be given. */
                Connected, /**< A connect has ended, well or not. */
            };

            /** @brief Names what a call on a non-blocking socket led to. */
            enum class SystemOutcome : std::uint8_t
            {
                Done,     /**< The call did its work, or the socket waited for is ready. */
                NotReady, /**< The call would have to wait, or the time of the wait is over. */
                PeerGone, /**< The connection is gone for good. */
                Failed,   /**< The OS refused the call. */
            };

            /** @brief Holds what one call led to. */
            struct SystemStep
            {
                /** @brief Holds the outcome. */
                SystemOutcome outcome = SystemOutcome::Done;

                /** @brief Holds the OS error behind the outcome, or 0. */
                int os_error = 0;

                /** @brief Counts the bytes the call moved. */
                std::size_t moved = 0;
            };

            /** @brief Names the call that ended a series of them. */
            struct FailedCall
            {
                const char* name = ""; /**< The call, as a string literal. */
                int os_error = 0;      /**< The error it gave. */
            };

            /** @brief Returns the OS socket behind a handle. */
            [[nodiscard]] inline SystemSocket to_system(NativeSocketHandle handle) noexcept
            {
                return static_cast<SystemSocket>(handle);
            }

            /** @brief Returns the handle of an OS socket, K_INVALID_SOCKET_HANDLE for none. */
            [[nodiscard]] inline NativeSocketHandle to_handle(SystemSocket socket) noexcept
            {
                return static_cast<NativeSocketHandle>(socket);
            }

            /** @brief Returns the error of this thread's last socket call. */
            [[nodiscard]] int last_error() noexcept;

            /** @brief Returns the text of the error that getaddrinfo() returned just before. */
            [[nodiscard]] std::string describe_lookup_error(int error);

            /** @brief Starts the OS's socket service once for the process, where it has one. */
            [[nodiscard]] std::optional<FailedCall> start_sockets() noexcept;

            /** @brief Makes a socket non-blocking and keeps it to this process. */
            [[nodiscard]] std::optional<FailedCall> prepare_socket(SystemSocket socket) noexcept;

            /** @brief Keeps a listener's port from other listeners, and lets a restart take it. */
            [[nodiscard]] std::optional<FailedCall> claim_port(SystemSocket socket) noexcept;

            /** @brief Returns whether a connect() that gave an error goes on in the background. */
            [[nodiscard]] bool is_connecting(int os_error) noexcept;

            /** @brief Returns whether only one client is gone when an accept() gave an error. */
            [[nodiscard]] bool is_client_gone(int os_error) noexcept;

            /** @brief Returns what a recv() or a send() that gave an error led to. */
            [[nodiscard]] SystemOutcome judge_transfer(int os_error) noexcept;

            /**
             * @brief Waits until a socket is ready.
             * @param timeout A negative one has no limit.
             * @return Done, NotReady when the time is over, or Failed.
             */
            [[nodiscard]] SystemStep wait_ready(SystemSocket socket, Readiness readiness,
                                                std::chrono::milliseconds timeout) noexcept;

            /**
             * @brief Waits until one of many sockets has an event its entry asks for, or has ended.
             * @param timeout A negative one has no limit.
             * @return Done, NotReady when the time is over, or Failed.
             */
            [[nodiscard]] SystemStep wait_any(SushiRuntime::span<PollEntry> entries,
                                              std::chrono::milliseconds timeout) noexcept;

            /** @brief Releases an OS socket. */
            void close_socket(SystemSocket socket) noexcept;
        } // namespace Detail
    } // namespace Distributed
} // namespace SushiRuntime
