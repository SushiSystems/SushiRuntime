/**************************************************************************/
/* worker_admission.hpp                                                   */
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
 * @file worker_admission.hpp
 * @brief Declares WorkerAdmission, which takes a connected peer to a registered worker.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    class Clock;

    namespace Distributed
    {
        class NodeReturn;
        class WorkerDirectory;

        namespace Wire
        {
            struct WorkerRegistration;
        }

        /** @brief Holds what WELCOME tells a worker about its session. */
        struct SessionTerms
        {
            std::chrono::milliseconds liveness_timeout{0}; /**< Silence that ends the session. */
            std::chrono::milliseconds ping_interval{0};    /**< Time between two pings. */
            std::uint32_t chunk_bytes = 0;                 /**< Bytes of one buffer chunk. */
        };

        /** @brief Returns the terms in force when a WELCOME is written. */
        using SessionTermsSource = std::function<SessionTerms()>;

        /**
         * @brief Takes a connected peer to a registered worker and answers it with WELCOME.
         *
         * The transport has checked the secret before it reports a peer. A worker that registers
         * may be the one a held node waits for, so the held nodes are offered again. It owns no
         * lock; any thread may call it.
         */
        class SUSHIRUNTIME_API WorkerAdmission final
        {
            public:
                /**
                 * @brief Builds it over bricks that outlive it.
                 * @param clock Read for the time a worker registers; outlives this object.
                 * @param session_id Names this master to its workers.
                 */
                WorkerAdmission(WorkerDirectory& directory, Transport& transport,
                                NodeReturn& returned, const Clock& clock,
                                SessionTermsSource terms, std::uint64_t session_id);

                WorkerAdmission(const WorkerAdmission&) = delete;
                WorkerAdmission& operator=(const WorkerAdmission&) = delete;
                WorkerAdmission(WorkerAdmission&&) = delete;
                WorkerAdmission& operator=(WorkerAdmission&&) = delete;

                /** @brief Expects a REGISTER from a peer that has just connected. */
                void expect(PeerID peer, const std::string& endpoint);

                /**
                 * @brief Returns whether a frame of this type is to be handled for this peer.
                 *
                 * REGISTER and GOODBYE pass for any known peer, every other type only for a
                 * registered worker. The rest is dropped unread.
                 */
                [[nodiscard]] bool admits(PeerID peer, MessageType type) const;

                /**
                 * @brief Registers a worker, answers with WELCOME and lets the worker take tasks.
                 *
                 * A worker that is registered already has missed its WELCOME and gets it again.
                 */
                void admit(PeerID peer, Wire::WorkerRegistration registration);

            private:
                /** @brief Sends a registered worker its id and the terms of the session. */
                void send_welcome(PeerID peer);

                /** @brief Logs the line of a worker that has just registered. */
                void log_registered(PeerID peer, std::size_t kernel_count) const;

                /// @brief Keeps the session of each peer and registers the worker.
                WorkerDirectory& directory_;

                /// @brief Carries the answers.
                Transport& transport_;

                /// @brief Offers the held nodes to a worker that registered.
                NodeReturn& returned_;

                /// @brief Tells when a worker registers.
                const Clock& clock_;

                /// @brief Returns what WELCOME says.
                SessionTermsSource terms_;

                /// @brief Names this master to its workers.
                std::uint64_t session_id_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
