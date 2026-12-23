/**************************************************************************/
/* control_frame.hpp                                                      */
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
 * @file control_frame.hpp
 * @brief Declares send_control(), which sends a frame nobody waits for and logs a refusal.
 * @author Mustafa Garip
 * @see modules/extension/frame_transport/README.md
 */

#pragma once

#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/frame_transport/frame_sending.hpp>
#include <SushiRuntime/frame_transport/frame_transport_log_category.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Returns the words a log line uses for a SendStatus. */
        [[nodiscard]] inline const char* send_status_words(SendStatus status) noexcept
        {
            switch (status)
            {
                case SendStatus::Queued:
                    return "queued";
                case SendStatus::QueueFull:
                    return "the peer's control queue is full";
                case SendStatus::UnknownPeer:
                    return "the peer has no open connection";
                case SendStatus::TooLong:
                    return "the payload is too long";
                case SendStatus::Stopped:
                    return "the transport is stopped";
            }
            return "unknown";
        }

        /**
         * @brief Sends a control frame; one that is not queued writes one DEBUG and is given up.
         * @tparam Message A wire message: it names its type as K_TYPE and has encode().
         */
        template <typename Message>
        void send_control(Transport& transport, PeerID peer, const Message& message)
        {
            const SendStatus sent = send_message(transport, peer, message);
            if (sent != SendStatus::Queued)
                SR_LOG_DEBUG(K_FRAME_TRANSPORT_LOG_CATEGORY,
                             "{} to peer {} was not queued: {}",
                             message_type_name(Message::K_TYPE), peer.value,
                             send_status_words(sent));
        }
    } // namespace Distributed
} // namespace SushiRuntime
