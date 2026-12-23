/**************************************************************************/
/* unproved_link.hpp                                                      */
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
 * @file unproved_link.hpp
 * @brief Declares UnprovedLink, a connection whose other end has not proved the secret yet.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/link_security/link_handshake.hpp>
#include <SushiRuntime/network_socket/native_socket_handle.hpp>
#include <SushiRuntime/network_socket/socket.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>
#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include "proved_link.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Holds how far a connection has come, and why it ended when it did. */
        struct LinkProgress
        {
            /** @brief Holds the state of the handshake. */
            HandshakeState state = HandshakeState::Open;

            /** @brief Says why, with the other end's address, once the state is Refused. */
            PeerRefusal refusal;
        };

        /**
         * @brief Moves the bytes of one handshake between a socket and a LinkHandshake.
         *
         * The limit is a time on the caller's clock, and no byte moves it.
         */
        class UnprovedLink final
        {
            public:
                /**
                 * @brief Takes a connection.
                 * @param handshake This side's part.
                 * @param now_ns The time from which @p limit counts.
                 * @param limit The time after which advance() refuses the connection.
                 */
                UnprovedLink(Socket socket, std::unique_ptr<LinkHandshake> handshake,
                             std::uint64_t now_ns, std::chrono::milliseconds limit);

                /** @brief Starts this side's part and sends the frame it speaks first with. */
                [[nodiscard]] LinkProgress open();

                /**
                 * @brief Reads the bytes that are due, answers them and refuses a link past its
                 *        limit.
                 * @param wait Longest wait for them; 0 takes what has arrived.
                 */
                [[nodiscard]] LinkProgress advance(std::uint64_t now_ns,
                                                   std::chrono::milliseconds wait);

                /** @brief Returns whether the limit has passed. */
                [[nodiscard]] bool is_overdue(std::uint64_t now_ns) const noexcept;

                /** @brief Returns the socket to wait on; it stays this object's. */
                [[nodiscard]] NativeSocketHandle native_handle() const noexcept;

                /** @brief Returns the address of the other end without its port. */
                [[nodiscard]] const std::string& address() const noexcept;

                /** @brief Returns the numeric `address:port` of the other end. */
                [[nodiscard]] const std::string& endpoint() const noexcept;

                /** @brief Gives the connection away. @pre The last state was Proven. */
                [[nodiscard]] ProvedLink release();

            private:
                /** @brief Sends the reply of a step and returns how far the step has come. */
                [[nodiscard]] LinkProgress settle(HandshakeStep step);

                /** @brief Returns the end of a connection whose socket failed. */
                [[nodiscard]] LinkProgress ended(const SocketResult& failure) const;

                /** @brief Reads off what has arrived, so closing does not cut the reply off. */
                void drain() noexcept;

                /// @brief The connected socket.
                Socket socket_;

                /// @brief Judges the other end's bytes.
                std::unique_ptr<LinkHandshake> handshake_;

                /// @brief The address of the other end.
                Endpoint other_end_;

                /// @brief The address and the port in words.
                std::string endpoint_;

                /// @brief When the connection is given up.
                std::uint64_t deadline_ns_;

                /// @brief The keys of a proven connection.
                std::optional<DirectionKeys> keys_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
