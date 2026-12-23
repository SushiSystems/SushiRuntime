/**************************************************************************/
/* guarded_events.cpp                                                     */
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
 * @file guarded_events.cpp
 * @brief Defines GuardedEvents over one guard that logs what an event threw.
 * @author Mustafa Garip
 * @see modules/extension/frame_transport/README.md
 */

#include <SushiRuntime/frame_transport/guarded_events.hpp>

#include <exception>
#include <utility>

#include <SushiRuntime/log/logger.hpp>

#include <SushiRuntime/frame_transport/frame_transport_log_category.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /**
             * @brief Makes a call and catches what escapes it.
             * @return What the exception said, or nothing when the call returned.
             */
            template <typename Call>
            std::optional<std::string> thrown_by(Call&& call) noexcept
            {
                try
                {
                    call();
                    return std::nullopt;
                }
                catch (const std::exception& error)
                {
                    return std::string(error.what());
                }
                catch (...)
                {
                    return std::string("an exception that is no std::exception");
                }
            }

            /** @brief Logs what a peer's event threw and returns the loss it causes. */
            PeerLoss fail_handler(PeerID peer, const std::string& endpoint, const char* event,
                                  std::size_t length, std::string&& what)
            {
                SR_LOG_ERROR(K_FRAME_TRANSPORT_LOG_CATEGORY,
                             "handler of {} ({} bytes) from {} (peer {}) threw '{}'; closing the "
                             "peer, the process continues",
                             event, length, endpoint, peer.value, what);
                PeerLoss loss;
                loss.cause = PeerLossCause::HandlerFailed;
                loss.text = std::move(what);
                return loss;
            }
        } // namespace

        GuardedEvents::GuardedEvents(TransportEvents& events) noexcept : events_(events)
        {

        }

        std::optional<PeerLoss> GuardedEvents::connected(PeerID peer,
                                                         const PeerDescription& info) noexcept
        {
            std::optional<std::string> thrown = thrown_by(
                [&]
                {
                    events_.on_peer_connected(peer, info);
                });
            if (!thrown.has_value())
                return std::nullopt;
            return fail_handler(peer, info.endpoint, "the connection event", 0,
                                std::move(*thrown));
        }

        std::optional<PeerLoss>
        GuardedEvents::frame(PeerID peer, const std::string& endpoint, MessageType type,
                             std::uint8_t flags,
                             SushiRuntime::span<const std::byte> payload) noexcept
        {
            std::optional<std::string> thrown = thrown_by(
                [&]
                {
                    events_.on_frame(peer, type, flags, payload);
                });
            if (!thrown.has_value())
                return std::nullopt;
            return fail_handler(peer, endpoint, message_type_name(type), payload.size(),
                                std::move(*thrown));
        }

        void GuardedEvents::lost(PeerID peer, const std::string& endpoint,
                                 const PeerLoss& loss) noexcept
        {
            const std::optional<std::string> thrown = thrown_by(
                [&]
                {
                    events_.on_peer_lost(peer, loss);
                });
            if (thrown.has_value())
                SR_LOG_ERROR(K_FRAME_TRANSPORT_LOG_CATEGORY,
                             "handler of the loss of {} (peer {}) threw '{}'; the peer is gone, "
                             "the process continues",
                             endpoint, peer.value, *thrown);
        }

        void GuardedEvents::refused(const PeerRefusal& refusal) noexcept
        {
            const std::optional<std::string> thrown = thrown_by(
                [&]
                {
                    events_.on_peer_refused(refusal);
                });
            if (thrown.has_value())
                SR_LOG_ERROR(K_FRAME_TRANSPORT_LOG_CATEGORY,
                             "handler of the refusal of {} threw '{}'; the connection is closed, "
                             "the process continues",
                             refusal.endpoint, *thrown);
        }

        void GuardedEvents::abandoned(const std::string& cause) noexcept
        {
            const std::optional<std::string> thrown = thrown_by(
                [&]
                {
                    events_.on_connect_abandoned(cause);
                });
            if (thrown.has_value())
                SR_LOG_ERROR(K_FRAME_TRANSPORT_LOG_CATEGORY,
                             "handler of an abandoned connection threw '{}'; the endpoint makes no "
                             "more attempts ({})",
                             *thrown, cause);
        }
    } // namespace Distributed
} // namespace SushiRuntime
