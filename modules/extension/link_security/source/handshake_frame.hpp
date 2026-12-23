/**************************************************************************/
/* handshake_frame.hpp                                                    */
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
 * @file handshake_frame.hpp
 * @brief Declares HandshakeFrame, the one frame a side of a handshake waits for.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_codec.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Collects a frame of a known type and length and refuses any other.
         *
         * The header is judged before a byte of the payload is asked for.
         */
        class HandshakeFrame final
        {
            public:
                /** @brief Waits for a frame of one type and one length. */
                HandshakeFrame(MessageType type, std::uint32_t payload_bytes);

                /** @brief Returns the frame that carries a message of fixed length. */
                template <typename Message>
                [[nodiscard]] static HandshakeFrame of()
                {
                    return HandshakeFrame(Message::K_TYPE, Message::K_PAYLOAD_BYTES);
                }

                /** @brief Returns the bytes missing of the header, then of the payload. */
                [[nodiscard]] std::size_t wanted() const noexcept;

                /**
                 * @brief Adds bytes, at most wanted() of them.
                 * @return The refusal of a header that is not the one due, or nothing.
                 */
                [[nodiscard]] std::optional<PeerRefusal> add(
                    SushiRuntime::span<const std::byte> bytes);

                /** @brief Returns whether the whole frame has arrived. */
                [[nodiscard]] bool is_complete() const noexcept;

                /** @brief Reads the payload. @pre is_complete(). */
                template <typename Message>
                [[nodiscard]] Message message() const
                {
                    Message decoded;
                    // The payload has the message's one length, so decoding it cannot fail.
                    static_cast<void>(Message::decode(payload(), decoded));
                    return decoded;
                }

            private:
                /** @brief Judges the header once its last byte has arrived. */
                [[nodiscard]] std::optional<PeerRefusal> judge_header() const;

                /** @brief Returns the payload's bytes. */
                [[nodiscard]] SushiRuntime::span<const std::byte> payload() const noexcept;

                /// @brief The type that is due.
                MessageType type_;

                /// @brief The payload length that is due.
                std::uint32_t payload_bytes_;

                /// @brief The bytes that have arrived.
                std::vector<std::byte> bytes_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
