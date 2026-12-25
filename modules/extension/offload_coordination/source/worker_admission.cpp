/**************************************************************************/
/* worker_admission.cpp                                                   */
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
 * @file worker_admission.cpp
 * @brief Defines WorkerAdmission.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/worker_admission.hpp>

#include <algorithm>
#include <limits>
#include <optional>
#include <utility>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>
#include <SushiRuntime/frame_transport/control_frame.hpp>

#include <SushiRuntime/offload_coordination/node_return.hpp>
#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns a count of milliseconds as the u32 a WELCOME field carries. */
            std::uint32_t to_wire_milliseconds(std::chrono::milliseconds duration) noexcept
            {
                const std::int64_t upper = std::numeric_limits<std::uint32_t>::max();
                return static_cast<std::uint32_t>(
                    std::clamp<std::int64_t>(duration.count(), 0, upper));
            }
        } // namespace

        WorkerAdmission::WorkerAdmission(WorkerDirectory& directory, Transport& transport,
                                         NodeReturn& returned, const Clock& clock,
                                         SessionTermsSource terms, std::uint64_t session_id)
            : directory_(directory),
              transport_(transport),
              returned_(returned),
              clock_(clock),
              terms_(std::move(terms)),
              session_id_(session_id)
        {

        }

        void WorkerAdmission::expect(PeerID peer, const std::string& endpoint)
        {
            directory_.add_peer(peer, endpoint, steady_time(clock_));
        }

        bool WorkerAdmission::admits(PeerID peer, MessageType type) const
        {
            const PeerStanding standing = directory_.standing(peer);
            if (standing == PeerStanding::Connected)
                return type == MessageType::Register || type == MessageType::Goodbye;
            return standing == PeerStanding::Registered;
        }

        void WorkerAdmission::admit(PeerID peer, Wire::WorkerRegistration registration)
        {
            if (directory_.standing(peer) == PeerStanding::Registered)
            {
                SR_LOG_DEBUG(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "worker {} registers again, so its WELCOME was lost; WELCOME is sent "
                             "again",
                             peer.value);
                send_welcome(peer);
                return;
            }

            // A peer that was closed meanwhile, or a closed directory, registers nobody.
            const std::size_t kernel_count = registration.operations.size();
            if (!directory_.register_worker(peer, std::move(registration), steady_time(clock_)))
                return;

            // A worker drops a task that reaches it before its WELCOME, so it takes tasks after it.
            send_welcome(peer);
            directory_.open_worker(peer);
            log_registered(peer, kernel_count);
            returned_.offer_held();
        }

        void WorkerAdmission::send_welcome(PeerID peer)
        {
            const SessionTerms terms = terms_();
            Wire::WelcomeMessage welcome;
            welcome.worker_id = peer.value;
            welcome.session_id = session_id_;
            welcome.liveness_timeout_ms = to_wire_milliseconds(terms.liveness_timeout);
            welcome.ping_interval_ms = to_wire_milliseconds(terms.ping_interval);
            welcome.chunk_bytes = terms.chunk_bytes;
            send_control(transport_, peer, welcome);
        }

        void WorkerAdmission::log_registered(PeerID peer, std::size_t kernel_count) const
        {
            const std::optional<WorkerIdentity> worker = directory_.identity(peer);
            if (!worker.has_value())
                return;

            SR_LOG_INFO(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                        "worker {} \"{}\" {} registered, {} kernels, build {}", peer.value,
                        worker->name, worker->endpoint, kernel_count, worker->build_id);
        }
    } // namespace Distributed
} // namespace SushiRuntime
