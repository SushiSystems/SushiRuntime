/**************************************************************************/
/* socket.hpp                                                             */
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
 * @file socket.hpp
 * @brief Declares Socket, one TCP connection that moves whole byte ranges.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <utility>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/endpoint.hpp>

#include <SushiRuntime/network_socket/native_socket_handle.hpp>
#include <SushiRuntime/network_socket/socket_option.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Holds the timeout that waits without a limit; any negative duration does. */
        inline constexpr std::chrono::milliseconds K_WAIT_FOREVER{-1};

        /**
         * @brief Owns one connected TCP socket and moves whole byte ranges through it.
         *
         * No member throws on an I/O failure. shutdown() may run on another thread while
         * read_exact() or write_all() waits; every other pair of calls needs the caller's
         * own ordering.
         */
        class SUSHIRUNTIME_API Socket final
        {
            public:
                /**
                 * @brief Creates a socket that is not open.
                 */
                Socket() noexcept = default;

                /**
                 * @brief Adopts an open, connected, non-blocking OS socket.
                 * @param handle Ownership passes to the object, which closes it.
                 */
                explicit Socket(NativeSocketHandle handle) noexcept : handle_(handle)
                {

                }

                /**
                 * @brief Closes the socket.
                 */
                ~Socket()
                {
                    close();
                }

                Socket(const Socket&)            = delete;
                Socket& operator=(const Socket&) = delete;

                /**
                 * @brief Takes the socket of @p other and leaves it not open.
                 */
                Socket(Socket&& other) noexcept
                    : handle_(std::exchange(other.handle_, K_INVALID_SOCKET_HANDLE)),
                      write_closed_(other.write_closed_.load()),
                      shut_down_(other.shut_down_.load())
                {

                }

                /**
                 * @brief Closes this socket, then takes the socket of @p other.
                 */
                Socket& operator=(Socket&& other) noexcept
                {
                    if (this != &other)
                    {
                        close();
                        handle_ = std::exchange(other.handle_, K_INVALID_SOCKET_HANDLE);
                        write_closed_.store(other.write_closed_.load());
                        shut_down_.store(other.shut_down_.load());
                    }
                    return *this;
                }

                /**
                 * @brief Resolves @p remote and connects to the first address that accepts.
                 * @param timeout Limit for each address, not for the whole call.
                 * @param set_option Sets TCP_NODELAY on the connected socket; a failure is logged
                 *        and the connection stands.
                 * @pre is_open() is false.
                 * @return The failure of the last address tried when none accepts.
                 */
                [[nodiscard]] SocketResult connect(const Endpoint& remote,
                                                   std::chrono::milliseconds timeout,
                                                   const SocketOptionSetter& set_option =
                                                       set_socket_option);

                /**
                 * @brief Reads until @p destination is full.
                 * @param idle_timeout Longest time with no byte arriving before Timeout.
                 * @return Closed when the peer ends the stream first; transferred counts the
                 * bytes read either way.
                 */
                [[nodiscard]] SocketResult read_exact(SushiRuntime::span<std::byte> destination,
                                                      std::chrono::milliseconds idle_timeout);

                /**
                 * @brief Writes every byte of @p source and raises no signal when the peer is gone.
                 * @param idle_timeout Longest time with no byte leaving before Timeout.
                 * @return Closed, with no OS call, on every call after one that did not return Ok.
                 */
                [[nodiscard]] SocketResult write_all(SushiRuntime::span<const std::byte> source,
                                                     std::chrono::milliseconds idle_timeout);

                /**
                 * @brief Reads the numeric address and the port of the peer.
                 */
                [[nodiscard]] SocketResult peer_endpoint(Endpoint& peer) const;

                /**
                 * @brief Ends both directions; a read or a write waiting on another thread returns
                 *        Closed within 100 ms, whether or not the peer answers.
                 */
                void shutdown() noexcept;

                /**
                 * @brief Releases the OS socket; does nothing when it is not open.
                 * @pre No other thread is inside a member of this object.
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

            private:
                /** @brief Holds the OS socket, or K_INVALID_SOCKET_HANDLE. */
                NativeSocketHandle handle_ = K_INVALID_SOCKET_HANDLE;

                /** @brief Turns true at the first write_all() that does not return Ok. */
                std::atomic<bool> write_closed_{false};

                /** @brief Turns true in shutdown(); a waiting read or write looks at it. */
                std::atomic<bool> shut_down_{false};
        };
    } // namespace Distributed
} // namespace SushiRuntime
