/**************************************************************************/
/* socket.cpp                                                             */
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
 * @file socket.cpp
 * @brief Defines Socket: connecting, and moving whole byte ranges over a non-blocking socket.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#include <SushiRuntime/network_socket/socket.hpp>

#include <algorithm>
#include <climits>
#include <optional>
#include <string>

#include "send_delay.hpp"
#include "socket_address.hpp"
#include "socket_failure.hpp"
#include "socket_platform.hpp"
#include "wait_limit.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            using Detail::FailedCall;
            using Detail::Readiness;
            using Detail::SystemOutcome;
            using Detail::SystemStep;

            /** @brief Bounds one wait of a read or a write before it looks at the shut flag. */
            constexpr std::chrono::milliseconds K_SHUT_POLL{100};

            /** @brief Bounds what one call moves; Winsock counts the bytes in an int. */
            constexpr std::size_t K_LONGEST_MOVE = INT_MAX;

            /** @brief Holds what a transfer needs beside its bytes. */
            struct Transfer
            {
                const char* call;                       /**< Names the OS call. */
                NativeSocketHandle socket;              /**< The socket. */
                Readiness readiness;                    /**< What to wait for while none moves. */
                std::chrono::milliseconds idle_timeout; /**< The longest time without a byte. */
                const std::atomic<bool>& is_shut;       /**< Ends a wait once it is true. */
            };

            /** @brief Reads what a recv() or a send() returned. */
            SystemStep to_step(std::ptrdiff_t moved) noexcept
            {
                if (moved > 0)
                    return SystemStep{SystemOutcome::Done, 0, static_cast<std::size_t>(moved)};
                if (moved == 0)
                    return SystemStep{SystemOutcome::PeerGone};
                const int error = Detail::last_error();
                return SystemStep{Detail::judge_transfer(error), error};
            }

            /**
             * @brief Waits until a byte can move, in slices, so a shutdown() ends the wait.
             * @return Done, NotReady after the idle timeout, PeerGone once shut, or Failed.
             */
            SystemStep wait_for(const Transfer& transfer) noexcept
            {
                const Detail::WaitLimit limit(transfer.idle_timeout);
                for (;;)
                {
                    if (transfer.is_shut.load(std::memory_order_acquire))
                        return SystemStep{SystemOutcome::PeerGone};
                    const std::chrono::milliseconds left = limit.left();
                    if (left.count() == 0)
                        return SystemStep{SystemOutcome::NotReady};

                    const SystemStep waited = Detail::wait_ready(
                        Detail::to_system(transfer.socket), transfer.readiness,
                        left.count() < 0 ? K_SHUT_POLL : std::min(left, K_SHUT_POLL));
                    if (waited.outcome != SystemOutcome::NotReady)
                        return waited;
                }
            }

            /**
             * @brief Moves bytes until @p size of them have moved, waiting while none can.
             * @param move Moves some of the bytes that follow as many as it is given.
             */
            template <typename Move>
            SocketResult move_all(const Transfer& transfer, std::size_t size, const Move& move)
            {
                SocketResult result;
                while (result.is_ok() && result.transferred < size)
                {
                    const std::size_t done = result.transferred;
                    SystemStep step = move(done, std::min(size - done, K_LONGEST_MOVE));
                    if (step.outcome == SystemOutcome::NotReady)
                        step = wait_for(transfer);
                    if (step.outcome != SystemOutcome::Done)
                        result = Detail::socket_failure(step, transfer.call);
                    result.transferred = done + step.moved;
                }
                return result;
            }

            /** @brief Connects a non-blocking socket to one address. */
            SystemStep connect_to(NativeSocketHandle handle, const addrinfo& address,
                                  std::chrono::milliseconds timeout) noexcept
            {
                const Detail::SystemSocket socket = Detail::to_system(handle);
                if (::connect(socket, address.ai_addr,
                              static_cast<Detail::SystemLength>(address.ai_addrlen)) == 0)
                    return SystemStep();
                const int refusal = Detail::last_error();
                if (!Detail::is_connecting(refusal))
                    return SystemStep{SystemOutcome::Failed, refusal};

                const SystemStep waited = Detail::wait_ready(socket, Readiness::Connected, timeout);
                if (waited.outcome != SystemOutcome::Done)
                    return waited;

                int ending = 0;
                Detail::SystemLength length = sizeof(ending);
                if (::getsockopt(socket, SOL_SOCKET, SO_ERROR, reinterpret_cast<char*>(&ending),
                                 &length) != 0)
                    ending = Detail::last_error();
                return ending == 0 ? SystemStep() : SystemStep{SystemOutcome::Failed, ending};
            }
        } // namespace

        SocketResult Socket::connect(const Endpoint& remote, std::chrono::milliseconds timeout,
                                     const SocketOptionSetter& set_option)
        {
            if (is_open())
                return Detail::socket_failure(SocketStatus::InvalidArgument, "connect", 0,
                                              "the socket is already open", remote.to_string());

            const Detail::AddressList addresses(remote);
            return addresses.try_each([&](const addrinfo& address, const std::string& name)
            {
                Socket candidate;
                if (const std::optional<FailedCall> refused =
                        Detail::open_socket(address, candidate.handle_))
                    return Detail::socket_failure(*refused, name);
                const SystemStep connected = connect_to(candidate.handle_, address, timeout);
                if (connected.outcome != SystemOutcome::Done)
                    return Detail::socket_failure(connected, "connect", name);

                Detail::disable_send_delay(candidate.handle_, set_option, name);
                handle_ = std::exchange(candidate.handle_, K_INVALID_SOCKET_HANDLE);
                write_closed_.store(false);
                return SocketResult();
            });
        }

        SocketResult Socket::read_exact(SushiRuntime::span<std::byte> destination,
                                        std::chrono::milliseconds idle_timeout)
        {
            const Transfer transfer{"recv", handle_, Readiness::Readable, idle_timeout, shut_down_};
            char* const bytes = reinterpret_cast<char*>(destination.data());
            return move_all(transfer, destination.size(), [&](std::size_t done, std::size_t most)
            {
                return to_step(
                    ::recv(Detail::to_system(handle_), bytes + done, static_cast<int>(most), 0));
            });
        }

        SocketResult Socket::write_all(SushiRuntime::span<const std::byte> source,
                                       std::chrono::milliseconds idle_timeout)
        {
            if (write_closed_.load())
                return Detail::socket_failure(SocketStatus::Closed, "send", 0,
                                              "an earlier write on this socket failed");

            const Transfer transfer{"send", handle_, Readiness::Writable, idle_timeout, shut_down_};
            const char* const bytes = reinterpret_cast<const char*>(source.data());
            const SocketResult result =
                move_all(transfer, source.size(), [&](std::size_t done, std::size_t most)
            {
                return to_step(::send(Detail::to_system(handle_), bytes + done,
                                      static_cast<int>(most), Detail::K_SEND_FLAGS));
            });
            if (!result.is_ok())
                write_closed_.store(true);
            return result;
        }

        SocketResult Socket::peer_endpoint(Endpoint& peer) const
        {
            if (const std::optional<FailedCall> refused = Detail::read_peer_endpoint(handle_, peer))
                return Detail::socket_failure(*refused);
            return SocketResult();
        }

        void Socket::shutdown() noexcept
        {
            shut_down_.store(true, std::memory_order_release);
            if (is_open())
                (void)::shutdown(Detail::to_system(handle_), Detail::K_BOTH_DIRECTIONS);
        }

        void Socket::close() noexcept
        {
            if (is_open())
                Detail::close_socket(Detail::to_system(handle_));
            handle_ = K_INVALID_SOCKET_HANDLE;
        }
    } // namespace Distributed
} // namespace SushiRuntime
