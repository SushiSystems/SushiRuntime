/**************************************************************************/
/* guarded_events.hpp                                                     */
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
 * @file guarded_events.hpp
 * @brief Declares GuardedEvents, which makes a transport's events and catches what escapes them.
 * @author Mustafa Garip
 * @see modules/extension/frame_transport/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Makes the events of a transport; an exception costs one peer, not the process.
         *
         * An event that throws writes one ERROR. Where a connection can end, the call returns the
         * loss the transport then reports. It holds no state, so calls for different peers may
         * overlap as TransportEvents allows.
         */
        class SUSHIRUNTIME_API GuardedEvents final
        {
            public:
                /** @brief Builds a guard over the receiver of the events, which outlives it. */
                explicit GuardedEvents(TransportEvents& events) noexcept;

                /** @brief Makes on_peer_connected(); returns the loss an exception causes. */
                [[nodiscard]] std::optional<PeerLoss>
                connected(PeerID peer, const PeerDescription& info) noexcept;

                /** @brief Makes on_frame(); returns the loss an exception causes. */
                [[nodiscard]] std::optional<PeerLoss>
                frame(PeerID peer, const std::string& endpoint, MessageType type,
                      std::uint8_t flags, SushiRuntime::span<const std::byte> payload) noexcept;

                /** @brief Makes on_peer_lost(). */
                void lost(PeerID peer, const std::string& endpoint, const PeerLoss& loss) noexcept;

                /** @brief Makes on_peer_refused(). */
                void refused(const PeerRefusal& refusal) noexcept;

                /** @brief Makes on_connect_abandoned(). */
                void abandoned(const std::string& cause) noexcept;

            private:
                /// @brief Receives the events.
                TransportEvents& events_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
