/**************************************************************************/
/* raw_peer.hpp                                                           */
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
 * @file raw_peer.hpp
 * @brief Declares RawPeer, one end of a TCP link that a test moves byte by byte.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/link_security/link_handshake.hpp>
#include <SushiRuntime/network_socket/socket.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>
#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

namespace SushiRuntime::Distributed::Test
{
    /** @brief Holds a frame read off a link whose frames are not sealed. */
    struct RawFrame
    {
        MessageType type = MessageType::Hello; /**< The type byte of the header. */
        std::vector<std::byte> payload;        /**< The payload. */
    };

    /**
     * @brief Speaks to a master or a worker over a bare socket, so a test can break the protocol.
     *
     * It reads and writes on the thread of the test, and each call ends after K_LIMIT.
     */
    class RawPeer final
    {
        public:
            /** @brief Longest a call waits for the other end. */
            static constexpr std::chrono::seconds K_LIMIT{30};

            /** @brief Takes a socket that a listener accepted. */
            explicit RawPeer(Socket accepted) noexcept : socket_(std::move(accepted))
            {

            }

            /** @brief Connects to @p target; is_open() says whether it did. */
            explicit RawPeer(const Endpoint& target)
            {
                static_cast<void>(socket_.connect(target, K_LIMIT));
            }

            /** @brief Returns whether the socket was connected and nobody closed it here. */
            [[nodiscard]] bool is_open() const noexcept
            {
                return socket_.is_open();
            }

            /** @brief Runs one side's handshake; true once the other end has proved the secret. */
            [[nodiscard]] bool prove(LinkHandshake& handshake)
            {
                HandshakeStep step = handshake.open();
                while (write(step.reply))
                {
                    if (step.state != HandshakeState::Open)
                        return step.state == HandshakeState::Proven;
                    const std::vector<std::byte> bytes = read(handshake.wanted());
                    if (bytes.empty())
                        return false;
                    step = handshake.take({bytes.data(), bytes.size()});
                }
                return false;
            }

            /** @brief Writes bytes as they are; false when they did not all leave. */
            [[nodiscard]] bool write(const std::vector<std::byte>& bytes)
            {
                return bytes.empty() ||
                       socket_.write_all({bytes.data(), bytes.size()}, K_LIMIT).is_ok();
            }

            /** @brief Writes a message as a frame without a seal; false when it did not leave. */
            template <typename Message>
            [[nodiscard]] bool send(const Message& message)
            {
                std::vector<std::byte> frame;
                return Wire::append_frame(message, 0, frame) == Wire::CodecStatus::Ok &&
                       write(frame);
            }

            /** @brief Reads exactly @p count bytes; empty when they did not come. */
            [[nodiscard]] std::vector<std::byte> read(std::size_t count)
            {
                std::vector<std::byte> bytes(count);
                if (!socket_.read_exact({bytes.data(), bytes.size()}, K_LIMIT).is_ok())
                    bytes.clear();
                return bytes;
            }

            /** @brief Reads a whole frame without a seal; nothing when none came. */
            [[nodiscard]] std::optional<RawFrame> read_frame()
            {
                const std::vector<std::byte> bytes = read(Wire::K_FRAME_HEADER_BYTES);
                Wire::FrameHeader header;
                if (Wire::decode_frame_header({bytes.data(), bytes.size()}, header) !=
                    Wire::FrameStatus::Ok)
                    return std::nullopt;

                RawFrame frame;
                frame.type = header.type;
                frame.payload = read(header.payload_length);
                if (frame.payload.size() != header.payload_length)
                    return std::nullopt;
                return frame;
            }

            /** @brief Returns whether the other end closes the link and sends no byte before. */
            [[nodiscard]] bool is_closed_unanswered()
            {
                std::byte byte{};
                const SocketResult read = socket_.read_exact({&byte, 1}, K_LIMIT);
                return read.status == SocketStatus::Closed || read.status == SocketStatus::Failed;
            }

            /** @brief Ends the link from this side. */
            void close() noexcept
            {
                socket_.close();
            }

        private:
            /// @brief The bare socket.
            Socket socket_;
    };
} // namespace SushiRuntime::Distributed::Test
