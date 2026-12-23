/**************************************************************************/
/* in_process_link.hpp                                                    */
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
 * @file in_process_link.hpp
 * @brief Declares InProcessLink, what the two ends of an in-memory connection share.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>

#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        class LinkReceiver;

        /** @brief Names the two ends of a connection on the fabric. */
        enum class LinkSide : std::uint8_t
        {
            Master, /**< The master endpoint. */
            Worker, /**< A worker endpoint. */
        };

        /** @brief Returns the array index of a side. */
        [[nodiscard]] constexpr std::size_t index_of(LinkSide side) noexcept
        {
            return static_cast<std::size_t>(side);
        }

        /** @brief Returns the other end of a connection. */
        [[nodiscard]] constexpr LinkSide other_side(LinkSide side) noexcept
        {
            return side == LinkSide::Master ? LinkSide::Worker : LinkSide::Master;
        }

        /**
         * @brief Holds what the two ends of one connection share.
         *
         * The worker's pump fills the worker half, then the master fills its own as it accepts;
         * `receivers` and `ids` are constant from there on.
         */
        struct InProcessLink
        {
            /** @brief The fabric's index of the worker endpoint. */
            std::size_t worker_index = 0;

            /** @brief The endpoint of each side, master first. */
            std::array<std::weak_ptr<LinkReceiver>, 2> receivers;

            /** @brief The id each side gave the connection. */
            std::array<PeerID, 2> ids;

            /** @brief Counts the frames waiting in each side's inbox. */
            std::array<std::atomic<std::uint32_t>, 2> backlog{};

            /** @brief Set by a side whose stream waits for the other side's backlog. */
            std::array<std::atomic<bool>, 2> is_throttled{};

            /** @brief Set once a side was told the connection ended. */
            std::array<std::atomic<bool>, 2> is_loss_sent{};
        };

        /** @brief Names what an endpoint finds in its inbox. */
        enum class InboundKind : std::uint8_t
        {
            Connected, /**< A worker connected; only a master receives it. */
            Frame,     /**< One frame from the other end. */
            Lost,      /**< The other end closed, stopped or refused a frame. */
        };

        /** @brief Holds one inbox entry. */
        struct Inbound
        {
            InboundKind kind = InboundKind::Frame; /**< What the entry is. */
            std::shared_ptr<InProcessLink> link;   /**< The connection it belongs to. */
            OutboundFrame frame;                   /**< The frame of a Frame entry. */
            PeerLoss loss;                         /**< The cause of a Lost entry. */
        };

        /** @brief Takes what the other end of a link sends; any thread calls it. */
        class LinkReceiver
        {
            public:
                /** @brief Destroys the receiver. */
                virtual ~LinkReceiver() = default;

                /** @brief Puts an entry in the inbox; a receiver that does not run discards it. */
                virtual void take(Inbound&& item) = 0;

                /** @brief Asks for a pump round, one waiting at a time. */
                virtual void wake() = 0;

            protected:
                LinkReceiver() = default;
                LinkReceiver(const LinkReceiver&) = default;
                LinkReceiver& operator=(const LinkReceiver&) = default;
                LinkReceiver(LinkReceiver&&) = default;
                LinkReceiver& operator=(LinkReceiver&&) = default;
        };

        /** @brief Passes an entry to one side of the link it names, if that end still lives. */
        inline void send_to(LinkSide destination, Inbound&& item)
        {
            const std::shared_ptr<LinkReceiver> receiver =
                item.link->receivers[index_of(destination)].lock();
            if (receiver != nullptr)
                receiver->take(std::move(item));
        }
    } // namespace Distributed
} // namespace SushiRuntime
