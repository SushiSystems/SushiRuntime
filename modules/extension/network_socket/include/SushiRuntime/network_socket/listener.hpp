/**************************************************************************/
/* listener.hpp                                                           */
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
 * @file listener.hpp
 * @brief Declares Listener, a listening TCP socket that hands out its connections.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#pragma once

#include <chrono>
#include <utility>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/transport/endpoint.hpp>

#include <SushiRuntime/network_socket/native_socket_handle.hpp>
#include <SushiRuntime/network_socket/socket.hpp>
#include <SushiRuntime/network_socket/socket_option.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Owns one listening TCP socket and hands out the connections it accepts.
         */
        class SUSHIRUNTIME_API Listener final
        {
            public:
                /**
                 * @brief Creates a listener that is not open.
                 */
                Listener() noexcept = default;

                /**
                 * @brief Closes the listener.
                 */
                ~Listener()
                {
                    close();
                }

                Listener(const Listener&)            = delete;
                Listener& operator=(const Listener&) = delete;

                /**
                 * @brief Takes the listener of @p other and leaves it not open.
                 */
                Listener(Listener&& other) noexcept
                    : handle_(std::exchange(other.handle_, K_INVALID_SOCKET_HANDLE)),
                      local_(std::move(other.local_))
                {

                }

                /**
                 * @brief Closes this listener, then takes the listener of @p other.
                 */
                Listener& operator=(Listener&& other) noexcept
                {
                    if (this != &other)
                    {
                        close();
                        handle_ = std::exchange(other.handle_, K_INVALID_SOCKET_HANDLE);
                        local_  = std::move(other.local_);
                    }
                    return *this;
                }

                /**
                 * @brief Binds the first address of @p bind_address that the OS grants and listens.
                 * @param bind_address The host must be given; port 0 takes any free port.
                 * @param backlog Pending connections the OS may queue; values below 1 become 1.
                 * @pre is_open() is false.
                 * @return A failure whose address and cause name the port and why it was refused.
                 */
                [[nodiscard]] SocketResult listen(const Endpoint& bind_address, int backlog);

                /**
                 * @brief Waits for one connection and returns it non-blocking.
                 * @param accepted Receives the connection; a socket it held is closed.
                 * @param timeout Longest wait before Timeout, so the caller can poll a stop flag.
                 * @param set_option Sets TCP_NODELAY on the accepted socket; a failure is logged
                 *        and the connection stands.
                 */
                [[nodiscard]] SocketResult accept(Socket& accepted,
                                                  std::chrono::milliseconds timeout,
                                                  const SocketOptionSetter& set_option =
                                                      set_socket_option);

                /**
                 * @brief Releases the OS socket; does nothing when it is not open.
                 * @pre No other thread is inside accept().
                 */
                void close() noexcept;

                /**
                 * @brief Returns whether the object holds an OS socket.
                 */
                [[nodiscard]] bool is_open() const noexcept
                {
                    return handle_ != K_INVALID_SOCKET_HANDLE;
                }

                /**
                 * @brief Returns the OS socket for a wait_any_readable(); it stays the object's.
                 */
                [[nodiscard]] NativeSocketHandle native_handle() const noexcept
                {
                    return handle_;
                }

                /**
                 * @brief Returns the numeric address and the port the OS bound.
                 * @pre listen() returned Ok.
                 */
                [[nodiscard]] const Endpoint& local_endpoint() const noexcept
                {
                    return local_;
                }

            private:
                /** @brief Holds the OS socket, or K_INVALID_SOCKET_HANDLE. */
                NativeSocketHandle handle_ = K_INVALID_SOCKET_HANDLE;

                /** @brief Holds the address and port the OS bound, read back after listen(). */
                Endpoint local_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
