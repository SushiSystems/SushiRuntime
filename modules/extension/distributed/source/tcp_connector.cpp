/**************************************************************************/
/* tcp_connector.cpp                                                      */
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
 * @file tcp_connector.cpp
 * @brief Defines TCPConnector: the attempts, the wait for a loss and the end of both.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#include "tcp_connector.hpp"

#include <memory>
#include <string>
#include <utility>

#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/frame_transport/connect_schedule.hpp>
#include <SushiRuntime/frame_transport/guarded_events.hpp>
#include <SushiRuntime/frame_transport/logged_attempt.hpp>
#include <SushiRuntime/link_security/worker_handshake.hpp>
#include <SushiRuntime/network_socket/socket.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>

#include <SushiRuntime/distributed/distributed_log_category.hpp>

#include "handshake_terms.hpp"
#include "peer_table.hpp"
#include "unproved_link.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns the limits a worker's options set for its schedule. */
            ConnectScheduleOptions schedule_options(const TCPWorkerOptions& options)
            {
                ConnectScheduleOptions limits;
                limits.connect_timeout = options.connect_timeout;
                limits.reconnect = options.reconnect;
                limits.backoff_initial = options.backoff_initial;
                limits.backoff_ceiling = options.backoff_ceiling;
                return limits;
            }

            /** @brief Bounds one wait for bytes of a handshake, and so how late stop() is seen. */
            constexpr std::chrono::milliseconds K_HANDSHAKE_POLL{100};

            /** @brief Formats a failed connect as the cause of a "cannot reach master" line. */
            std::string describe_unreachable(const Endpoint& master, const SocketResult& result)
            {
                std::string text = "cannot reach master " + master.to_string();
                if (!result.address.empty())
                    text.append(" (").append(result.address).append(")");
                text.append(": ").append(result.cause);
                if (result.os_error != 0)
                    text.append(" (os error ").append(std::to_string(result.os_error)).append(")");
                return text;
            }

            /** @brief Returns whether the other end answered, with something no master would. */
            constexpr bool is_wrong_answer(PeerRefusalCause cause) noexcept
            {
                return cause == PeerRefusalCause::WrongProof ||
                       cause == PeerRefusalCause::VersionMismatch ||
                       cause == PeerRefusalCause::NotAHandshake;
            }
        } // namespace

        TCPConnector::TCPConnector(Endpoint master, TCPWorkerOptions options, PeerTable& peers)
            : master_(std::move(master)), options_(std::move(options)), peers_(peers)
        {

        }

        OpeningResult TCPConnector::open()
        {
            if (master_.host.empty() || master_.port == 0)
                return OpeningResult{
                    TransportResult{TransportStatus::InvalidArgument,
                                    "cannot connect to '" + master_.to_string() +
                                        "': the master needs a host and a port above 0"},
                    std::nullopt};
            return OpeningResult{
                check_handshake_terms(master_, options_.secret, options_.handshake_timeout),
                std::nullopt};
        }

        void TCPConnector::run()
        {
            ConnectSchedule schedule(schedule_options(options_), clock_.now_ns());
            while (!peers_.is_shut())
            {
                const NextWait wait = attempt(schedule);
                if (!wait.has_value() || peers_.wait_shut_for(*wait))
                    return;
            }
        }

        void TCPConnector::close() noexcept
        {

        }

        TCPConnector::NextWait TCPConnector::attempt(ConnectSchedule& schedule)
        {
            Socket socket;
            const SocketResult connected = socket.connect(master_, options_.attempt_timeout);
            if (!connected.is_ok())
                return after_no_answer(describe_unreachable(master_, connected), schedule);

            UnprovedLink link(std::move(socket),
                              std::make_unique<WorkerHandshake>(options_.secret.bytes()),
                              clock_.now_ns(), options_.handshake_timeout);
            const LinkProgress progress = prove(link);
            if (progress.state == HandshakeState::Open)
                return std::nullopt;
            if (progress.state == HandshakeState::Refused)
                return after_refusal(progress.refusal, schedule);

            schedule.on_connected(clock_.now_ns());
            SR_LOG_DEBUG(K_DISTRIBUTED_LOG_CATEGORY, "connected to master {} ({}) at attempt {}",
                         master_.to_string(), link.endpoint(), schedule.attempts());
            if (!peers_.open(link.release()) || peers_.wait_until_no_peer())
                return std::nullopt;
            peers_.join_lost();
            return after_loss(schedule);
        }

        LinkProgress TCPConnector::prove(UnprovedLink& link) const
        {
            LinkProgress progress = link.open();
            while (progress.state == HandshakeState::Open && !peers_.is_shut())
                progress = link.advance(clock_.now_ns(), K_HANDSHAKE_POLL);
            return progress;
        }

        TCPConnector::NextWait TCPConnector::after_no_answer(const std::string& cause,
                                                             ConnectSchedule& schedule)
        {
            const NextWait wait = schedule.on_failed(clock_.now_ns());
            if (!wait.has_value())
                give_up(cause + "; gave up after " +
                        std::to_string(options_.connect_timeout.count()) + " s and " +
                        std::to_string(schedule.attempts()) + " attempts");
            else if (is_logged_attempt(schedule.attempts()))
                SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY, "{}; attempt {}, next in {} ms", cause,
                            schedule.attempts(), wait->count());
            return wait;
        }

        TCPConnector::NextWait TCPConnector::after_refusal(const PeerRefusal& refusal,
                                                           ConnectSchedule& schedule)
        {
            GuardedEvents(peers_).refused(refusal);
            const NextWait wait = is_wrong_answer(refusal.cause)
                                      ? schedule.on_refused(clock_.now_ns())
                                      : schedule.on_failed(clock_.now_ns());
            if (!wait.has_value())
                give_up("the handshake with master " + master_.to_string() + " failed, attempt " +
                        std::to_string(schedule.attempts()));
            return wait;
        }

        TCPConnector::NextWait TCPConnector::after_loss(ConnectSchedule& schedule)
        {
            const NextWait wait = schedule.on_lost(clock_.now_ns());
            if (!wait.has_value())
                give_up("the connection to master " + master_.to_string() +
                        " ended and reconnecting is off");
            return wait;
        }

        void TCPConnector::give_up(const std::string& cause)
        {
            GuardedEvents(peers_).abandoned(cause);
        }
    } // namespace Distributed
} // namespace SushiRuntime
