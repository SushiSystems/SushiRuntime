/**************************************************************************/
/* peer_table.cpp                                                         */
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
 * @file peer_table.cpp
 * @brief Defines PeerTable: the connections by id, their relayed events and the shut flag.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#include "peer_table.hpp"

#include <utility>

namespace SushiRuntime
{
    namespace Distributed
    {
        PeerTable::PeerTable(const PeerConnectionOptions& options) : options_(options)
        {

        }

        void PeerTable::set_receiver(TransportEvents& receiver) noexcept
        {
            receiver_ = &receiver;
        }

        bool PeerTable::open(ProvedLink link)
        {
            const PeerID peer{next_peer_.fetch_add(1)};
            std::shared_ptr<PeerConnection> connection =
                std::make_shared<PeerConnection>(peer, std::move(link), options_, *this);
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (is_shut_)
                    return false;
                peers_.emplace(peer.value, Entry{connection, true});
                ++open_peers_;
            }
            connection->start();
            if (connection->is_finished())
                reap_finished();
            return true;
        }

        std::shared_ptr<PeerConnection> PeerTable::find(PeerID peer) const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            const auto found = peers_.find(peer.value);
            if (found == peers_.end() || !found->second.is_open)
                return nullptr;
            return found->second.connection;
        }

        std::size_t PeerTable::open_count() const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            return open_peers_;
        }

        void PeerTable::reap_finished()
        {
            while (std::shared_ptr<PeerConnection> finished = take(is_finished))
            {
                finished->stop();
                wake_.notify_all();
            }
        }

        void PeerTable::join_lost()
        {
            while (std::shared_ptr<PeerConnection> lost = take(is_lost))
                lost->stop();
        }

        void PeerTable::shut() noexcept
        {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                is_shut_ = true;
            }
            wake_.notify_all();
        }

        bool PeerTable::is_shut() const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            return is_shut_;
        }

        bool PeerTable::wait_shut_for(std::chrono::milliseconds time)
        {
            std::unique_lock<std::mutex> lock(mutex_);
            return wake_.wait_for(lock, time,
                                  [this]
                                  {
                                      return is_shut_;
                                  });
        }

        bool PeerTable::wait_until_no_peer()
        {
            std::unique_lock<std::mutex> lock(mutex_);
            wake_.wait(lock,
                       [this]
                       {
                           return is_shut_ || open_peers_ == 0;
                       });
            return is_shut_;
        }

        void PeerTable::stop_all() noexcept
        {
            for (;;)
            {
                std::shared_ptr<PeerConnection> connection;
                {
                    std::lock_guard<std::mutex> lock(mutex_);
                    if (peers_.empty())
                        return;
                    connection = std::move(peers_.begin()->second.connection);
                    peers_.erase(peers_.begin());
                }
                connection->stop();
                std::lock_guard<std::mutex> lock(mutex_);
                retired_.bytes_sent += connection->bytes_sent();
                retired_.bytes_received += connection->bytes_received();
            }
        }

        TransportStatistics PeerTable::totals() const noexcept
        {
            std::lock_guard<std::mutex> lock(mutex_);
            TransportStatistics sum = retired_;
            for (const auto& item : peers_)
            {
                sum.bytes_sent += item.second.connection->bytes_sent();
                sum.bytes_received += item.second.connection->bytes_received();
            }
            return sum;
        }

        void PeerTable::on_peer_connected(PeerID peer, const PeerDescription& info)
        {
            receiver_->on_peer_connected(peer, info);
        }

        void PeerTable::on_frame(PeerID peer, MessageType type, std::uint8_t flags,
                                 SushiRuntime::span<const std::byte> payload)
        {
            receiver_->on_frame(peer, type, flags, payload);
        }

        void PeerTable::on_peer_lost(PeerID peer, const PeerLoss& loss)
        {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                const auto found = peers_.find(peer.value);
                if (found != peers_.end() && found->second.is_open)
                {
                    found->second.is_open = false;
                    --open_peers_;
                }
            }
            receiver_->on_peer_lost(peer, loss);
            wake_.notify_all();
        }

        void PeerTable::on_peer_refused(const PeerRefusal& refusal)
        {
            receiver_->on_peer_refused(refusal);
        }

        void PeerTable::on_connect_abandoned(const std::string& cause)
        {
            receiver_->on_connect_abandoned(cause);
        }

        bool PeerTable::is_finished(const Entry& entry) noexcept
        {
            return entry.connection->is_finished();
        }

        bool PeerTable::is_lost(const Entry& entry) noexcept
        {
            return !entry.is_open;
        }

        std::shared_ptr<PeerConnection>
        PeerTable::take(bool (*is_due)(const Entry&) noexcept)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (auto entry = peers_.begin(); entry != peers_.end(); ++entry)
            {
                if (!is_due(entry->second))
                    continue;
                std::shared_ptr<PeerConnection> taken = std::move(entry->second.connection);
                if (entry->second.is_open)
                    --open_peers_;
                retired_.bytes_sent += taken->bytes_sent();
                retired_.bytes_received += taken->bytes_received();
                peers_.erase(entry);
                return taken;
            }
            return nullptr;
        }
    } // namespace Distributed
} // namespace SushiRuntime
