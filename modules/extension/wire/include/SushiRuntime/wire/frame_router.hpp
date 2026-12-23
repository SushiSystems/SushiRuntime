/**************************************************************************/
/* frame_router.hpp                                                       */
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
 * @file frame_router.hpp
 * @brief Declares FrameRouter, which decodes a frame and calls the handler of its message.
 * @author Mustafa Garip
 * @see modules/extension/wire/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <utility>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/wire/message_router.hpp>
#include <SushiRuntime/wire/wire_codec.hpp>

namespace SushiRuntime::Distributed::Wire
{
    /** @brief Describes a frame whose payload does not decode. */
    struct MalformedFrame
    {
        MessageType type = MessageType{}; /**< The type the header named. */
        std::size_t length = 0;           /**< The bytes of the payload. */
        DecodeResult decoded;             /**< Where decoding stopped, and why. */
    };

    /**
     * @brief Passes each frame to the one handler of its type, decoded.
     *
     * A payload that does not decode goes to the refusal and reaches no handler. Handlers are set
     * before the first frame arrives; route() is const, so reader threads may then call it at once.
     */
    class FrameRouter final
    {
        public:
            /** @brief Names the callable that receives each frame that does not decode. */
            using Refusal = std::function<void(PeerID, const MalformedFrame&)>;

            /** @brief Builds a router without a handler. */
            explicit FrameRouter(Refusal refuse) : refuse_(std::move(refuse))
            {

            }

            FrameRouter(const FrameRouter&) = delete;
            FrameRouter& operator=(const FrameRouter&) = delete;
            FrameRouter(FrameRouter&&) = delete;
            FrameRouter& operator=(FrameRouter&&) = delete;

            /**
             * @brief Sets the handler of one message, replacing the one set before.
             * @tparam Message A wire message: it names its type as K_TYPE and has decode().
             * @tparam Handler Callable as `void(PeerID, std::uint8_t flags, Message&)`.
             */
            template <typename Message, typename Handler>
            void on(Handler handler)
            {
                using Payload = SushiRuntime::span<const std::byte>;
                router_.set_handler(
                    Message::K_TYPE,
                    [this, handler = std::move(handler)](PeerID peer, std::uint8_t flags,
                                                         Payload payload)
                    {
                        Message message;
                        const DecodeResult decoded = Message::decode(payload, message);
                        if (decoded.ok())
                            handler(peer, flags, message);
                        else
                            refuse_(peer,
                                    MalformedFrame{Message::K_TYPE, payload.size(), decoded});
                    });
            }

            /** @brief Decodes a frame and calls the handler of its type, or the refusal. */
            [[nodiscard]] RouteStatus route(PeerID peer, MessageType type, std::uint8_t flags,
                                            SushiRuntime::span<const std::byte> payload) const
            {
                return router_.route(type, peer, flags, payload);
            }

        private:
            /// @brief Receives each frame that does not decode.
            Refusal refuse_;

            /// @brief The handler of each message type.
            MessageRouter<PeerID, std::uint8_t, SushiRuntime::span<const std::byte>> router_;
    };
} // namespace SushiRuntime::Distributed::Wire
