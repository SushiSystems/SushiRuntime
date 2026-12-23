/**************************************************************************/
/* tcp_acceptor.cpp                                                       */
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
 * @file tcp_acceptor.cpp
 * @brief Defines TCPAcceptor: the listener, the one wait and the refusal at the limit.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#include "tcp_acceptor.hpp"

#include <chrono>
#include <optional>
#include <utility>
#include <vector>

#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/frame_transport/guarded_events.hpp>
#include <SushiRuntime/frame_transport/logged_attempt.hpp>
#include <SushiRuntime/link_security/frame_encoder.hpp>
#include <SushiRuntime/network_socket/native_socket_handle.hpp>
#include <SushiRuntime/network_socket/socket.hpp>
#include <SushiRuntime/network_socket/socket_wait.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/distributed/distributed_log_category.hpp>

#include "handshake_terms.hpp"
#include "peer_table.hpp"
#include "unproved_links.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Bounds one wait for a connection or its bytes. */
            constexpr std::chrono::milliseconds K_ARRIVAL_POLL{100};

            /** @brief Holds the wait after a call the OS refused. */
            constexpr std::chrono::milliseconds K_FAILURE_PAUSE{200};

            /** @brief Bounds the write of a REJECT(busy) to a worker that gets no slot. */
            constexpr std::chrono::milliseconds K_REFUSAL_WRITE_LIMIT{250};
        } // namespace

        TCPAcceptor::TCPAcceptor(TCPMasterOptions options, PeerTable& peers)
            : options_(std::move(options)), peers_(peers)
        {

        }

        OpeningResult TCPAcceptor::open()
        {
            const TransportResult checked = check_options();
            if (!checked.is_ok())
                return OpeningResult{checked, std::nullopt};

            const SocketResult listening = listener_.listen(options_.bind, options_.backlog);
            if (!listening.is_ok())
                return OpeningResult{
                    TransportResult{TransportStatus::BindFailed,
                                    "cannot listen on " + options_.bind.to_string() + ": " +
                                        describe(listening) +
                                        "; if another process holds the port, choose another or "
                                        "stop it"},
                    std::nullopt};

            address_ = listener_.local_endpoint().to_string();
            SR_LOG_INFO(K_DISTRIBUTED_LOG_CATEGORY, "listening on {}, authentication {}", address_,
                        options_.secret.empty() ? "off" : "on");
            return OpeningResult{TransportResult(), listener_.local_endpoint()};
        }

        void TCPAcceptor::run()
        {
            UnprovedLinks unproved(options_.max_unproved_peers, options_.handshake_timeout,
                                   options_.secret.bytes(), peers_);
            std::vector<NativeSocketHandle> handles;
            std::vector<bool> ready;
            while (!peers_.is_shut())
            {
                peers_.reap_finished();

                handles.clear();
                unproved.append_handles(handles);
                handles.push_back(listener_.native_handle());
                const SocketResult waited =
                    wait_any_readable({handles.data(), handles.size()}, ready, K_ARRIVAL_POLL);
                if (waited.status == SocketStatus::Failed)
                    pause_after(waited);

                // The entries of the unproved connections come first, so they keep their places.
                for (ProvedLink& link : unproved.advance(ready, clock_.now_ns()))
                {
                    if (!admit(std::move(link)))
                        return;
                }
                if (ready.back())
                    take_arrival(unproved);
            }
        }

        void TCPAcceptor::close() noexcept
        {
            listener_.close();
        }

        TransportResult TCPAcceptor::check_options() const
        {
            if (options_.bind.host.empty() || options_.max_peers == 0 ||
                options_.max_unproved_peers == 0)
                return TransportResult{TransportStatus::InvalidArgument,
                                       "cannot listen on '" + options_.bind.to_string() +
                                           "': the bind host is empty, or max_peers or "
                                           "max_unproved_peers is 0"};
            return check_handshake_terms(options_.bind, options_.secret,
                                         options_.handshake_timeout);
        }

        void TCPAcceptor::take_arrival(UnprovedLinks& unproved)
        {
            Socket accepted;
            const SocketResult result =
                listener_.accept(accepted, std::chrono::milliseconds::zero());
            if (result.is_ok())
                unproved.add(std::move(accepted), clock_.now_ns());
            else if (result.status != SocketStatus::Timeout)
                pause_after(result);
        }

        void TCPAcceptor::pause_after(const SocketResult& failure)
        {
            if (is_logged_attempt(++failures_))
                SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY,
                            "cannot take connections on {}: {}; failure {}, next try in {} ms",
                            address_, describe(failure), failures_, K_FAILURE_PAUSE.count());
            static_cast<void>(peers_.wait_shut_for(K_FAILURE_PAUSE));
        }

        bool TCPAcceptor::admit(ProvedLink link)
        {
            const std::size_t open_peers = peers_.open_count();
            if (open_peers < options_.max_peers)
                return peers_.open(std::move(link));

            refuse(std::move(link), open_peers);
            return true;
        }

        void TCPAcceptor::refuse(ProvedLink link, std::size_t open_peers)
        {
            Wire::RejectMessage reject;
            reject.reason = Wire::RejectReason::Busy;
            reject.sender_version = Wire::K_PROTOCOL_VERSION;
            reject.text = "the master takes no more peers";

            OutboundFrame frame;
            frame.type = Wire::RejectMessage::K_TYPE;
            bool is_told = reject.encode(frame.payload) == Wire::CodecStatus::Ok;
            if (is_told)
            {
                std::vector<std::byte> bytes;
                FrameEncoder(link.keys).encode(frame, bytes);
                bytes.insert(bytes.end(), frame.payload.begin(), frame.payload.end());
                is_told =
                    link.socket.write_all({bytes.data(), bytes.size()}, K_REFUSAL_WRITE_LIMIT)
                        .is_ok();
            }

            PeerRefusal refusal;
            refusal.cause = PeerRefusalCause::Busy;
            refusal.endpoint = link.info.endpoint;
            refusal.text = std::to_string(open_peers) + " peers are open, REJECT(busy) " +
                           (is_told ? "sent" : "not sent");
            GuardedEvents(peers_).refused(refusal);
        }
    } // namespace Distributed
} // namespace SushiRuntime
