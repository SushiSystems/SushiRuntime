/**************************************************************************/
/* peer_departure.cpp                                                     */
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
 * @file peer_departure.cpp
 * @brief Defines PeerDeparture.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/peer_departure.hpp>

#include <cstddef>
#include <exception>
#include <vector>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/wire/departure_words.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/frame_transport/control_frame.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>

#include <SushiRuntime/offload_coordination/node_return.hpp>
#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>
#include <SushiRuntime/offload_coordination/producer_table.hpp>
#include <SushiRuntime/offload_coordination/rebuild_order.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns the cause of a loss in words, with the transport's detail. */
            std::string describe(const PeerLoss& loss)
            {
                std::string words = Wire::loss_cause_words(loss.cause);
                if (!loss.text.empty())
                    words += " (" + loss.text + ")";
                return words;
            }
        } // namespace

        struct PeerDeparture::Retired
        {
            /** @brief What the directory knew about the peer. */
            RemovedPeer peer;

            /** @brief Whether the master was leaving when the peer went. */
            bool while_leaving = false;

            /** @brief The tasks of the worker that went back to the scheduler. */
            std::size_t tasks_returned = 0;
        };

        PeerDeparture::PeerDeparture(WorkerDirectory& directory, PendingTasks& pending,
                                     ProducerTable& producers, Transport& transport,
                                     NodeReturn& returned) noexcept
            : directory_(directory),
              pending_(pending),
              producers_(producers),
              transport_(transport),
              returned_(returned)
        {

        }

        void PeerDeparture::lost(PeerID peer, const PeerLoss& loss)
        {
            const Retired retired = retire(peer);
            if (!retired.peer.known)
                return;

            if (loss.cause == PeerLossCause::MalformedFrame ||
                loss.cause == PeerLossCause::BadSeal)
                closed_malformed_.fetch_add(1, std::memory_order_relaxed);

            // Whoever closed a stranger here has logged why.
            if (loss.cause == PeerLossCause::ClosedLocally && !retired.peer.registered)
            {
                SR_LOG_DEBUG(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "{} (peer {}) closed before it registered: {}",
                             retired.peer.endpoint, peer.value, describe(loss));
                return;
            }
            log_left(peer, retired, describe(loss));
        }

        void PeerDeparture::leave(PeerID peer, const Wire::GoodbyeMessage& goodbye)
        {
            close(peer, Wire::goodbye_words(goodbye));
        }

        void PeerDeparture::drop(PeerID peer, const std::string& cause)
        {
            close(peer, cause);
        }

        void PeerDeparture::drop_malformed(PeerID peer, const std::string& cause)
        {
            if (close(peer, cause))
                closed_malformed_.fetch_add(1, std::memory_order_relaxed);
        }

        void PeerDeparture::dismiss_all(std::chrono::milliseconds limit) noexcept
        {
            // A peer that connects from here on is sent away as it is announced.
            is_leaving_.store(true, std::memory_order_release);
            try
            {
                std::vector<PeerID> peers;
                directory_.list_peers(peers);
                for (const PeerID peer : peers)
                    dismiss(peer);

                const std::size_t staying = directory_.wait_until_empty(limit);
                if (staying > 0)
                    SR_LOG_WARN(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                                "{} peers did not close their connection within {} ms of this "
                                "master's GOODBYE; the master closes them",
                                staying, limit.count());
            }
            catch (const std::exception& error)
            {
                SR_LOG_WARN(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                            "GOODBYE did not go to every peer: {}; a worker that got none takes "
                            "this master for lost",
                            error.what());
            }
            catch (...)
            {
                SR_LOG_WARN(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                            "GOODBYE did not go to every peer: unknown exception; a worker that "
                            "got none takes this master for lost");
            }
        }

        void PeerDeparture::dismiss_if_leaving(PeerID peer)
        {
            if (is_leaving_.load(std::memory_order_acquire))
                dismiss(peer);
        }

        PeerDepartureStatistics PeerDeparture::statistics() const noexcept
        {
            PeerDepartureStatistics snapshot;
            snapshot.workers_lost = workers_lost_.load(std::memory_order_relaxed);
            snapshot.closed_malformed = closed_malformed_.load(std::memory_order_relaxed);
            return snapshot;
        }

        void PeerDeparture::dismiss(PeerID peer)
        {
            Wire::GoodbyeMessage goodbye;
            goodbye.reason = Wire::GoodbyeReason::Detach;
            goodbye.text = "the master stops";
            send_control(transport_, peer, goodbye);
        }

        PeerDeparture::Retired PeerDeparture::retire(PeerID peer)
        {
            Retired retired;
            retired.while_leaving = is_leaving_.load(std::memory_order_acquire);
            retired.peer = directory_.remove_peer(peer);
            if (!retired.peer.registered || retired.while_leaving)
                return retired;

            // The count rises before the worker's tasks go back to the scheduler.
            workers_lost_.fetch_add(1, std::memory_order_relaxed);

            std::vector<PendingTask> tasks;
            pending_.take_for_worker(peer, tasks);

            // Each version the worker alone held is rebuilt by its producer, which runs first.
            std::vector<LostInstance> lost;
            producers_.lose(peer, lost);
            const std::size_t rebuilt_elsewhere = order_for_rebuild(
                SushiRuntime::span<const LostInstance>(lost.data(), lost.size()), tasks);
            if (!lost.empty())
                SR_LOG_INFO(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                            "worker {} held {} current versions; their producers run again, "
                            "{} of them through another removal",
                            peer.value, lost.size(), rebuilt_elsewhere);

            retired.tasks_returned =
                returned_.resubmit(SushiRuntime::span<PendingTask>(tasks.data(), tasks.size()));
            return retired;
        }

        void PeerDeparture::log_left(PeerID peer, const Retired& retired,
                                     const std::string& cause)
        {
            if (retired.while_leaving)
                SR_LOG_DEBUG(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "peer {} {} is gone while this master leaves: {}", peer.value,
                             retired.peer.endpoint, cause);
            else if (retired.peer.registered)
                SR_LOG_WARN(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                            "worker {} \"{}\" {} lost: {}; {} tasks returned to the scheduler",
                            peer.value, retired.peer.name, retired.peer.endpoint, cause,
                            retired.tasks_returned);
            else
                SR_LOG_WARN(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                            "{} (peer {}) closed before it registered: {}", retired.peer.endpoint,
                            peer.value, cause);
        }

        bool PeerDeparture::close(PeerID peer, const std::string& cause)
        {
            // Sends to the peer fail from here, so a dispatch racing this is undone.
            transport_.close_peer(peer);

            const Retired retired = retire(peer);
            if (retired.peer.known)
                log_left(peer, retired, cause);
            return retired.peer.known;
        }
    } // namespace Distributed
} // namespace SushiRuntime
