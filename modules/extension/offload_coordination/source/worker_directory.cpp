/**************************************************************************/
/* worker_directory.cpp                                                   */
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
 * @file worker_directory.cpp
 * @brief Implements the master's record of each peer, its liveness and its slots.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/worker_directory.hpp>

#include <algorithm>
#include <utility>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/machine/link_bandwidth.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Bounds a wait so that adding it to the clock's reading cannot overflow. */
            constexpr std::chrono::milliseconds K_LONGEST_WAIT = std::chrono::hours(24 * 365);
        } // namespace

        WorkerDirectory::WorkerDirectory() = default;

        WorkerDirectory::~WorkerDirectory() = default;

        void WorkerDirectory::add_peer(PeerID peer, std::string endpoint,
                                       std::chrono::steady_clock::time_point now)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto [position, inserted] = sessions_.try_emplace(peer.value);
            if (!inserted)
                return;

            Session& session = position->second;
            session.endpoint = std::move(endpoint);
            session.connected_at = now;
            session.last_frame = now;
        }

        bool WorkerDirectory::register_worker(PeerID peer, Wire::WorkerRegistration registration,
                                              std::chrono::steady_clock::time_point now)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto position = sessions_.find(peer.value);
            if (closed_ || position == sessions_.end() || position->second.is_registered)
                return false;

            Session& session = position->second;
            session.worker = std::move(registration);
            session.last_frame = now;
            session.is_registered = true;
            return true;
        }

        void WorkerDirectory::open_worker(PeerID worker)
        {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                Session* const session = worker_session(worker);
                if (closed_ || session == nullptr || session->is_alive)
                    return;

                for (const OperationID operation : session->worker.operations)
                    ++workers_per_operation_[operation.value];

                session->is_alive = true;
                alive_count_.fetch_add(1, std::memory_order_relaxed);
                device_generation_.fetch_add(1, std::memory_order_release);
            }

            changed_.notify_all();
        }

        RemovedPeer WorkerDirectory::remove_peer(PeerID peer)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            RemovedPeer removed;
            const auto position = sessions_.find(peer.value);
            if (position == sessions_.end())
                return removed;

            Session& session = position->second;
            retire(session);
            removed.known = true;
            removed.registered = session.is_registered;
            removed.name = std::move(session.worker.facts.name);
            removed.endpoint = std::move(session.endpoint);
            sessions_.erase(position);
            changed_.notify_all();
            return removed;
        }

        PeerStanding WorkerDirectory::standing(PeerID peer) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto position = sessions_.find(peer.value);
            if (position == sessions_.end())
                return PeerStanding::Unknown;
            return position->second.is_registered ? PeerStanding::Registered
                                                  : PeerStanding::Connected;
        }

        void WorkerDirectory::note_frame(PeerID peer, std::chrono::steady_clock::time_point now)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto position = sessions_.find(peer.value);
            if (position != sessions_.end())
                position->second.last_frame = std::max(position->second.last_frame, now);
        }

        void WorkerDirectory::note_pong(PeerID peer, std::uint32_t rtt_micros,
                                        std::uint64_t free_mem)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            Session* const session = worker_session(peer);
            if (session == nullptr)
                return;

            session->rtt_micros = rtt_micros;
            session->free_mem = free_mem;
        }

        void WorkerDirectory::note_output_chunk(PeerID peer, std::uint64_t bytes, bool last,
                                                std::chrono::steady_clock::time_point now)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            Session* const session = worker_session(peer);
            if (session == nullptr)
                return;

            if (!session->transfer_started)
            {
                session->transfer_started = now;
                session->transfer_bytes = 0;
            }
            else
            {
                session->transfer_bytes += bytes;
            }
            if (!last)
                return;

            const double seconds =
                std::chrono::duration<double>(now - *session->transfer_started).count();
            session->bytes_per_second =
                weighted_bandwidth(session->bytes_per_second, session->transfer_bytes, seconds);
            session->transfer_started.reset();
        }

        void WorkerDirectory::note_heartbeat(PeerID peer, std::uint32_t queue_depth,
                                             std::uint64_t cache_bytes)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            Session* const session = worker_session(peer);
            if (session == nullptr)
                return;

            session->queue_depth = queue_depth;
            session->cache_bytes = cache_bytes;
        }

        std::optional<PeerID> WorkerDirectory::take_slot(WorkerChooser& chooser)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            offers_.clear();
            for (const auto& [id, session] : sessions_)
            {
                if (session.is_alive)
                    offers_.push_back(offer_of(id, session));
            }

            const std::optional<std::size_t> chosen = chooser.choose(
                SushiRuntime::span<const WorkerOffer>(offers_.data(), offers_.size()));
            if (!chosen.has_value() || *chosen >= offers_.size() || !offers_[*chosen].has_room())
                return std::nullopt;

            const PeerID worker{static_cast<std::uint32_t>(offers_[*chosen].load.worker_id)};
            ++sessions_.find(worker.value)->second.inflight;
            return worker;
        }

        void WorkerDirectory::free_slot(PeerID worker) noexcept
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            Session* const session = worker_session(worker);
            if (session != nullptr && session->inflight > 0)
                --session->inflight;
        }

        void WorkerDirectory::take_silent(std::chrono::steady_clock::time_point now,
                                          std::chrono::milliseconds liveness,
                                          std::vector<PeerID>& out)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            for (auto& [id, session] : sessions_)
            {
                if (!session.is_alive || now - session.last_frame <= liveness)
                    continue;

                out.push_back(PeerID{id});
                retire(session);
            }
        }

        void WorkerDirectory::take_unregistered(std::chrono::steady_clock::time_point now,
                                                std::chrono::milliseconds limit,
                                                std::vector<PeerID>& out)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            for (auto& [id, session] : sessions_)
            {
                if (session.is_registered || session.is_overdue_listed)
                    continue;
                if (now - session.connected_at <= limit)
                    continue;

                out.push_back(PeerID{id});
                session.is_overdue_listed = true;
            }
        }

        void WorkerDirectory::list_workers(std::vector<PeerID>& out) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& [id, session] : sessions_)
            {
                if (session.is_alive)
                    out.push_back(PeerID{id});
            }
        }

        void WorkerDirectory::list_peers(std::vector<PeerID>& out) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& entry : sessions_)
                out.push_back(PeerID{entry.first});
        }

        bool WorkerDirectory::supports(OperationID op) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            return workers_per_operation_.count(op.value) != 0;
        }

        std::size_t WorkerDirectory::alive_count() const noexcept
        {
            return alive_count_.load(std::memory_order_relaxed);
        }

        bool WorkerDirectory::wait_for_workers(std::size_t count,
                                               std::chrono::milliseconds timeout)
        {
            const auto reached = [this, count]
            {
                return alive_count_.load(std::memory_order_relaxed) >= count;
            };

            std::unique_lock<std::mutex> lock(mutex_);
            changed_.wait_for(lock, std::min(timeout, K_LONGEST_WAIT),
                              [this, &reached] { return closed_ || reached(); });
            return !closed_ && reached();
        }

        std::size_t WorkerDirectory::wait_until_empty(std::chrono::milliseconds timeout)
        {
            std::unique_lock<std::mutex> lock(mutex_);
            changed_.wait_for(lock, std::min(timeout, K_LONGEST_WAIT),
                              [this] { return sessions_.empty(); });
            return sessions_.size();
        }

        std::optional<WorkerIdentity> WorkerDirectory::identity(PeerID worker) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const auto position = sessions_.find(worker.value);
            if (position == sessions_.end() || !position->second.is_registered)
                return std::nullopt;

            const Session& session = position->second;
            return WorkerIdentity{session.worker.facts.name, session.endpoint,
                                  session.worker.build_id};
        }

        void WorkerDirectory::snapshot(std::chrono::steady_clock::time_point now,
                                       std::vector<WorkerSnapshot>& out) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& [id, session] : sessions_)
            {
                if (!session.is_alive)
                    continue;

                const auto silence = std::chrono::duration_cast<std::chrono::milliseconds>(
                    now - session.last_frame);

                WorkerSnapshot worker;
                worker.id = id;
                worker.name = session.worker.facts.name;
                worker.endpoint = session.endpoint;
                worker.facts = session.worker.facts;
                worker.inflight = session.inflight;
                worker.rtt_micros = session.rtt_micros;
                worker.free_mem = session.free_mem;
                worker.queue_depth = session.queue_depth;
                worker.cache_bytes = session.cache_bytes;
                worker.ms_since_last_frame = static_cast<std::uint64_t>(
                    std::max<std::chrono::milliseconds::rep>(silence.count(), 0));
                out.push_back(std::move(worker));
            }
        }

        void WorkerDirectory::list_devices(std::vector<WorkerDeviceEntry>& out) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            for (const auto& [id, session] : sessions_)
            {
                if (!session.is_alive || !session.runs_parts)
                    continue;

                const std::vector<DeviceFacts>& devices = session.worker.facts.devices;
                for (std::size_t index = 0; index < devices.size(); ++index)
                {
                    WorkerDeviceEntry entry;
                    entry.worker = PeerID{id};
                    entry.device_index = index;
                    entry.facts = devices[index];
                    if (index < session.worker.profiles.size())
                        entry.profile = session.worker.profiles[index];
                    entry.rtt_micros = session.rtt_micros;
                    entry.bytes_per_second = session.bytes_per_second;
                    out.push_back(std::move(entry));
                }
            }
        }

        std::uint64_t WorkerDirectory::device_generation() const noexcept
        {
            return device_generation_.load(std::memory_order_acquire);
        }

        void WorkerDirectory::refuse_parts(PeerID worker)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            Session* const session = worker_session(worker);
            if (session == nullptr || !session->runs_parts)
                return;

            session->runs_parts = false;
            device_generation_.fetch_add(1, std::memory_order_release);
        }

        void WorkerDirectory::close() noexcept
        {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                closed_ = true;
                for (auto& [id, session] : sessions_)
                    retire(session);
            }

            changed_.notify_all();
        }

        WorkerOffer WorkerDirectory::offer_of(std::uint32_t id, const Session& session) noexcept
        {
            WorkerOffer offer;
            offer.load.worker_id = static_cast<int>(id);
            offer.load.alive = true;
            offer.load.inflight = session.inflight;
            offer.load.free_mem = session.free_mem;
            offer.load.rtt_micros = session.rtt_micros;
            offer.load.bytes_per_second = session.bytes_per_second;
            offer.load.facts = &session.worker.facts;
            offer.operations = SushiRuntime::span<const OperationID>(
                session.worker.operations.data(), session.worker.operations.size());
            offer.max_jobs = session.worker.max_jobs;
            offer.runs_parts = session.runs_parts;
            return offer;
        }

        WorkerDirectory::Session* WorkerDirectory::worker_session(PeerID worker) noexcept
        {
            const auto position = sessions_.find(worker.value);
            if (position == sessions_.end() || !position->second.is_registered)
                return nullptr;
            return &position->second;
        }

        void WorkerDirectory::retire(Session& session) noexcept
        {
            if (!session.is_alive)
                return;

            session.is_alive = false;
            alive_count_.fetch_sub(1, std::memory_order_relaxed);
            device_generation_.fetch_add(1, std::memory_order_release);
            for (const OperationID operation : session.worker.operations)
            {
                const auto count = workers_per_operation_.find(operation.value);
                if (--count->second == 0)
                    workers_per_operation_.erase(count);
            }
        }
    } // namespace Distributed
} // namespace SushiRuntime
