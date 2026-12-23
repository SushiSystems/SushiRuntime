/**************************************************************************/
/* in_process_endpoint.cpp                                                */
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
 * @file in_process_endpoint.cpp
 * @brief Defines InProcessEndpoint: the inbox, the connections and one round of the pump.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#include "in_process_endpoint.hpp"

#include <chrono>
#include <utility>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/frame_transport/outbox.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

#include "frame_faults.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Caps the frames waiting in a receiver before a stream stops being pulled. */
            constexpr std::uint32_t K_STREAM_WINDOW_FRAMES = 16;
        } // namespace

        /** @brief Holds one end of a connection: its id and what it owes the other end. */
        struct InProcessEndpoint::Connection
        {
            /** @brief Builds an open end with an empty outbox. */
            Connection(std::shared_ptr<InProcessLink> shared, PeerID peer, std::size_t capacity)
                : link(std::move(shared)), id(peer), outbox(capacity)
            {

            }

            std::shared_ptr<InProcessLink> link; /**< What both ends share. */
            PeerID id;                           /**< The id this end's endpoint uses. */
            Outbox outbox;                       /**< The frames and streams this end sends. */
        };

        InProcessEndpoint::InProcessEndpoint(std::shared_ptr<FrameFaults> faults, LinkSide side,
                                             std::size_t control_queue_frames,
                                             std::unique_ptr<TransportDrive> drive)
            : faults_(std::move(faults)), side_(side),
              control_queue_frames_(control_queue_frames), drive_(std::move(drive))
        {
            SR_VERIFY(drive_ != nullptr, "InProcessTransport: pass a drive, not null.");
        }

        Result<void> InProcessEndpoint::open(TransportEvents& events,
                                             TransportDrive::Round after_round)
        {
            events_.emplace(events);
            after_round_ = std::move(after_round);
            Result<void> driven = drive_->start(
                [endpoint = weak_from_this()]
                {
                    if (const std::shared_ptr<InProcessEndpoint> held = endpoint.lock())
                        held->run_round();
                });
            if (!driven)
                return driven;

            {
                std::lock_guard<std::mutex> lock(mutex_);
                is_open_.store(true);
            }
            wake();
            return driven;
        }

        void InProcessEndpoint::close() noexcept
        {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                is_open_.store(false);
                inbox_.clear();
            }
            drive_->stop();

            announced_.clear();
            for (;;)
            {
                std::shared_ptr<Connection> connection;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (table_.empty())
                        return;
                    connection = std::move(table_.begin()->second);
                    table_.erase(table_.begin());
                }
                connection->outbox.close();
                tell_lost(connection->link, "the peer stopped");
            }
        }

        SendStatus InProcessEndpoint::send(PeerID peer, MessageType type,
                                           SushiRuntime::span<const std::byte> payload)
        {
            const std::shared_ptr<Connection> connection = find(peer);
            if (connection == nullptr)
                return SendStatus::UnknownPeer;
            // The Outbox holds at least one frame, so a bound of 0 is kept here.
            if (control_queue_frames_ == 0)
                return SendStatus::QueueFull;
            const SendStatus status = connection->outbox.push_control(type, payload);
            if (status == SendStatus::Queued)
                wake();
            return status;
        }

        SendStatus InProcessEndpoint::send_stream(PeerID peer, std::unique_ptr<FrameSource> source)
        {
            const std::shared_ptr<Connection> connection = find(peer);
            if (connection == nullptr)
            {
                source.reset();
                return SendStatus::UnknownPeer;
            }
            const SendStatus status = connection->outbox.push_stream(std::move(source));
            if (status == SendStatus::Queued)
                wake();
            return status;
        }

        void InProcessEndpoint::close_peer(PeerID peer) noexcept
        {
            const std::shared_ptr<Connection> connection = find(peer);
            if (connection == nullptr)
                return;
            connection->outbox.close();
            wake();
        }

        TransportStatistics InProcessEndpoint::statistics() const noexcept
        {
            TransportStatistics result;
            result.bytes_sent = bytes_sent_.load(std::memory_order_relaxed);
            result.bytes_received = bytes_received_.load(std::memory_order_relaxed);
            return result;
        }

        void InProcessEndpoint::take(Inbound&& item)
        {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (!is_open_.load())
                    return;
                if (item.kind == InboundKind::Frame)
                    item.link->backlog[index_of(side_)].fetch_add(1);
                inbox_.push_back(std::move(item));
            }
            wake();
        }

        void InProcessEndpoint::wake()
        {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (is_round_posted_ || !is_open_.load())
                    return;
                is_round_posted_ = true;
            }
            drive_->post_round();
        }

        void InProcessEndpoint::wake_at(std::uint64_t at_ns)
        {
            drive_->post_round_at(at_ns);
        }

        std::uint64_t InProcessEndpoint::now() const noexcept
        {
            return drive_->now();
        }

        bool InProcessEndpoint::has_connection() const noexcept
        {
            return !announced_.empty();
        }

        bool InProcessEndpoint::connect_to(InProcessEndpoint& master, std::size_t worker_index)
        {
            const PeerID peer{next_peer_.fetch_add(1)};
            const std::shared_ptr<InProcessLink> link = std::make_shared<InProcessLink>();
            link->worker_index = worker_index;
            link->ids[index_of(side_)] = peer;
            link->receivers[index_of(side_)] = weak_from_this();
            const std::shared_ptr<Connection> connection =
                std::make_shared<Connection>(link, peer, control_queue_frames_);
            {
                std::lock_guard<std::mutex> lock(mutex_);
                table_.emplace(peer.value, connection);
            }

            if (!master.accept(link))
            {
                std::lock_guard<std::mutex> lock(mutex_);
                table_.erase(peer.value);
                return false;
            }
            announce(connection);
            return true;
        }

        void InProcessEndpoint::abandon(const std::string& cause)
        {
            events_->abandoned(cause);
        }

        bool InProcessEndpoint::accept(const std::shared_ptr<InProcessLink>& link)
        {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (!is_open_.load())
                    return false;
                const PeerID peer{next_peer_.fetch_add(1)};
                link->ids[index_of(side_)] = peer;
                link->receivers[index_of(side_)] = weak_from_this();
                table_.emplace(peer.value,
                               std::make_shared<Connection>(link, peer, control_queue_frames_));

                Inbound item;
                item.kind = InboundKind::Connected;
                item.link = link;
                inbox_.push_back(std::move(item));
            }
            wake();
            return true;
        }

        void InProcessEndpoint::run_round()
        {
            std::deque<Inbound> batch;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                is_round_posted_ = false;
                if (!is_open_.load())
                    return;
                batch.swap(inbox_);
            }
            for (Inbound& item : batch)
            {
                if (!is_open_.load())
                    return;
                deliver(item);
            }
            if (flush_round())
                wake();
            if (after_round_ && is_open_.load())
                after_round_();
        }

        void InProcessEndpoint::deliver(Inbound& item)
        {
            const PeerID peer = item.link->ids[index_of(side_)];
            if (item.kind == InboundKind::Connected)
            {
                if (const std::shared_ptr<Connection> connection = find(peer))
                    announce(connection);
                return;
            }
            if (item.kind == InboundKind::Frame)
                release_backlog(*item.link);

            const auto found = announced_.find(peer.value);
            if (found == announced_.end())
            {
                if (item.kind == InboundKind::Frame)
                    tell_lost(item.link, "the connection is closed on this end");
                return;
            }
            const std::shared_ptr<Connection> connection = found->second;
            if (item.kind == InboundKind::Lost)
            {
                lose(connection, item.loss, false);
                return;
            }

            const OutboundFrame& frame = item.frame;
            bytes_received_.fetch_add(Wire::K_FRAME_HEADER_BYTES + frame.payload.size(),
                                      std::memory_order_relaxed);
            const std::optional<PeerLoss> caused =
                events_->frame(peer, peer_name(*item.link), frame.type, frame.flags,
                               {frame.payload.data(), frame.payload.size()});
            if (caused.has_value())
                lose(connection, *caused, true);
        }

        void InProcessEndpoint::release_backlog(InProcessLink& link) const
        {
            link.backlog[index_of(side_)].fetch_sub(1);
            if (!link.is_throttled[index_of(other_side(side_))].exchange(false))
                return;
            if (const std::shared_ptr<LinkReceiver> sender =
                    link.receivers[index_of(other_side(side_))].lock())
                sender->wake();
        }

        void InProcessEndpoint::announce(const std::shared_ptr<Connection>& connection)
        {
            announced_.emplace(connection->id.value, connection);
            const std::optional<PeerLoss> caused = events_->connected(
                connection->id, PeerDescription{peer_name(*connection->link)});
            if (caused.has_value())
                lose(connection, *caused, true);
        }

        void InProcessEndpoint::lose(const std::shared_ptr<Connection>& connection,
                                     const PeerLoss& loss, bool tells_other)
        {
            announced_.erase(connection->id.value);
            {
                std::lock_guard<std::mutex> lock(mutex_);
                table_.erase(connection->id.value);
            }
            connection->outbox.close();
            if (tells_other)
                tell_lost(connection->link, "the peer closed the connection");
            if (is_open_.load())
                events_->lost(connection->id, peer_name(*connection->link), loss);
        }

        void InProcessEndpoint::tell_lost(const std::shared_ptr<InProcessLink>& link,
                                          const char* text) const
        {
            const LinkSide destination = other_side(side_);
            if (faults_->is_cut(link->worker_index) ||
                link->is_loss_sent[index_of(destination)].exchange(true))
                return;
            Inbound item;
            item.kind = InboundKind::Lost;
            item.link = link;
            item.loss.cause = PeerLossCause::ClosedByPeer;
            item.loss.text = text;
            send_to(destination, std::move(item));
        }

        bool InProcessEndpoint::flush_round()
        {
            round_.clear();
            for (const auto& item : announced_)
                round_.push_back(item.second);

            bool has_moved = false;
            for (const std::shared_ptr<Connection>& connection : round_)
            {
                Outbox& outbox = connection->outbox;
                if (outbox.control_depth() == 0 && outbox.stream_count() > 0 &&
                    is_window_full(*connection->link))
                    continue;

                const PopStatus popped = outbox.pop(scratch_, std::chrono::milliseconds(0));
                if (popped == PopStatus::Frame)
                {
                    bytes_sent_.fetch_add(Wire::K_FRAME_HEADER_BYTES + scratch_.payload.size(),
                                          std::memory_order_relaxed);
                    faults_->carry(connection->link, other_side(side_), std::move(scratch_));
                    has_moved = true;
                }
                else if (popped == PopStatus::Closed)
                {
                    lose(connection, PeerLoss{PeerLossCause::ClosedLocally, std::string()},
                         true);
                }
            }
            round_.clear();
            return has_moved;
        }

        bool InProcessEndpoint::is_window_full(InProcessLink& link) const
        {
            const std::atomic<std::uint32_t>& backlog = link.backlog[index_of(other_side(side_))];
            std::atomic<bool>& is_throttled = link.is_throttled[index_of(side_)];
            if (backlog.load() < K_STREAM_WINDOW_FRAMES)
                return false;
            is_throttled.store(true);
            if (backlog.load() >= K_STREAM_WINDOW_FRAMES)
                return true;
            is_throttled.store(false);
            return false;
        }

        std::shared_ptr<InProcessEndpoint::Connection> InProcessEndpoint::find(PeerID peer) const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = table_.find(peer.value);
            return found == table_.end() ? nullptr : found->second;
        }

        std::string InProcessEndpoint::peer_name(const InProcessLink& link) const
        {
            return side_ == LinkSide::Master
                       ? "in-process worker " + std::to_string(link.worker_index)
                       : std::string("in-process master");
        }
    } // namespace Distributed
} // namespace SushiRuntime
