/**************************************************************************/
/* peer_departure.hpp                                                     */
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
 * @file peer_departure.hpp
 * @brief Declares PeerDeparture, which forgets a peer and gives the tasks of a worker back.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        class NodeReturn;
        class PendingTasks;
        class ProducerTable;
        class WorkerDirectory;

        namespace Wire
        {
            struct GoodbyeMessage;
        }

        /** @brief Holds how many peers left, by the reason a caller asks about. */
        struct PeerDepartureStatistics
        {
            std::uint64_t workers_lost = 0;     /**< Workers that left a master that serves. */
            std::uint64_t closed_malformed = 0; /**< Peers closed for a frame that is not sound. */
        };

        /**
         * @brief Ends the session of a peer that left, said GOODBYE, broke the protocol or is sent
         *        away.
         *
         * The tasks of a worker go back to the scheduler, the producers of the data it alone held
         * first. The directory forgets a peer once, so of two calls for one peer the second does
         * nothing and logs nothing. It owns no lock; any thread may call it.
         */
        class SUSHIRUNTIME_API PeerDeparture final
        {
            public:
                /** @brief Builds it over bricks that outlive it. */
                PeerDeparture(WorkerDirectory& directory, PendingTasks& pending,
                              ProducerTable& producers, Transport& transport,
                              NodeReturn& returned) noexcept;

                PeerDeparture(const PeerDeparture&) = delete;
                PeerDeparture& operator=(const PeerDeparture&) = delete;
                PeerDeparture(PeerDeparture&&) = delete;
                PeerDeparture& operator=(PeerDeparture&&) = delete;

                /** @brief Ends the session of a peer whose connection the transport lost. */
                void lost(PeerID peer, const PeerLoss& loss);

                /** @brief Closes the connection of a peer that said GOODBYE. */
                void leave(PeerID peer, const Wire::GoodbyeMessage& goodbye);

                /**
                 * @brief Closes a peer.
                 * @param cause Follows the peer's name in the log line.
                 */
                void drop(PeerID peer, const std::string& cause);

                /**
                 * @brief Closes a peer for bytes that do not decode, and counts it.
                 * @param cause Follows the peer's name in the log line.
                 */
                void drop_malformed(PeerID peer, const std::string& cause);

                /**
                 * @brief Says GOODBYE to every connected peer and waits for each to close.
                 *
                 * From here on a peer that goes is no worker lost, and its tasks stay pending.
                 * @param limit Bounds the wait; one WARN counts the peers that stay past it.
                 * @pre The directory is closed, so no peer registers.
                 */
                void dismiss_all(std::chrono::milliseconds limit) noexcept;

                /** @brief Says GOODBYE to a peer that has just connected to a master that leaves. */
                void dismiss_if_leaving(PeerID peer);

                /** @brief Returns the counters; reads atomics and takes no lock. */
                [[nodiscard]] PeerDepartureStatistics statistics() const noexcept;

            private:
                /** @brief Holds what the directory knew of a peer and the tasks it gave back. */
                struct Retired;

                /** @brief Queues a GOODBYE for a peer, which closes its connection on it. */
                void dismiss(PeerID peer);

                /** @brief Forgets a peer; gives the tasks of a worker back unless the master leaves. */
                [[nodiscard]] Retired retire(PeerID peer);

                /** @brief Logs one line for a peer the directory knew. */
                static void log_left(PeerID peer, const Retired& retired,
                                     const std::string& cause);

                /**
                 * @brief Closes a peer, ends its session and logs one line.
                 * @return False when the directory had forgotten the peer.
                 */
                bool close(PeerID peer, const std::string& cause);

                /// @brief Forgets the peer.
                WorkerDirectory& directory_;

                /// @brief Owns the nodes of the worker's tasks.
                PendingTasks& pending_;

                /// @brief Knows which versions the worker alone held.
                ProducerTable& producers_;

                /// @brief Closes the connection.
                Transport& transport_;

                /// @brief Takes the nodes back.
                NodeReturn& returned_;

                /// @brief Set by dismiss_all(): the peers are sent away.
                std::atomic<bool> is_leaving_{false};

                /// @brief Workers that left before dismiss_all().
                std::atomic<std::uint64_t> workers_lost_{0};

                /// @brief Peers closed for a frame that does not decode or was changed on its way.
                std::atomic<std::uint64_t> closed_malformed_{0};
        };
    } // namespace Distributed
} // namespace SushiRuntime
