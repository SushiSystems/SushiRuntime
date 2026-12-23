/**************************************************************************/
/* tcp_transport.cpp                                                      */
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
 * @file tcp_transport.cpp
 * @brief Defines TCPTransport: its one thread and the way of a frame to its connection.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#include <SushiRuntime/distributed/tcp_transport.hpp>

#include <string>
#include <system_error>
#include <thread>
#include <utility>

#include <SushiRuntime/transport/transport_lifecycle.hpp>

#include "connection_opener.hpp"
#include "peer_connection.hpp"
#include "peer_table.hpp"
#include "tcp_acceptor.hpp"
#include "tcp_connector.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns the settings each connection of either side takes. */
            template <typename Options>
            PeerConnectionOptions connection_options(const Options& options)
            {
                PeerConnectionOptions result;
                result.control_queue_frames = options.control_queue_frames;
                result.write_idle_timeout = options.write_idle_timeout;
                return result;
            }
        } // namespace

        /**
         * @brief Holds one endpoint: its connections, the way it gets them and its one thread.
         */
        struct TCPTransport::Impl
        {
            /** @brief Builds an endpoint with no opener, which its factory sets. */
            explicit Impl(const PeerConnectionOptions& options) : peers(options)
            {

            }

            /** @brief Opens the endpoint and starts its thread, or takes nothing. */
            [[nodiscard]] TransportResult open(TransportEvents& events);

            /** @brief Ends the thread and every connection. */
            void close();

            /// @brief The connections and the relay of their events.
            PeerTable peers;

            /// @brief Opens the connections; it reads peers, so it goes first.
            std::unique_ptr<ConnectionOpener> opener;

            /// @brief The address a master listens on; set before any event is made.
            Endpoint listening_on;

            /// @brief Runs the opener.
            std::thread service;

            /// @brief Lets the endpoint open once and close once.
            TransportLifecycle lifecycle{"the TCP transport"};
        };

        TransportResult TCPTransport::Impl::open(TransportEvents& events)
        {
            OpeningResult opened = opener->open();
            if (!opened.result.is_ok())
                return opened.result;

            if (opened.listening_on.has_value())
            {
                listening_on = *opened.listening_on;
                opened.result.message = listening_on.to_string();
            }
            peers.set_receiver(events);
            try
            {
                service = std::thread(
                    [this]
                    {
                        opener->run();
                    });
            }
            catch (const std::system_error& error)
            {
                peers.shut();
                opener->close();
                return TransportResult{TransportStatus::Failed,
                                       std::string("cannot start the thread of the TCP "
                                                   "transport: ") +
                                           error.what()};
            }
            return opened.result;
        }

        void TCPTransport::Impl::close()
        {
            peers.shut();
            if (service.joinable())
                service.join();
            opener->close();
            peers.stop_all();
        }

        TCPTransport::TCPTransport(std::unique_ptr<Impl> impl) noexcept : impl_(std::move(impl))
        {

        }

        std::shared_ptr<TCPTransport> TCPTransport::make_master(TCPMasterOptions options)
        {
            std::unique_ptr<Impl> impl = std::make_unique<Impl>(connection_options(options));
            impl->opener = std::make_unique<TCPAcceptor>(std::move(options), impl->peers);
            return std::shared_ptr<TCPTransport>(new TCPTransport(std::move(impl)));
        }

        std::shared_ptr<TCPTransport> TCPTransport::make_worker(Endpoint master,
                                                                TCPWorkerOptions options)
        {
            std::unique_ptr<Impl> impl = std::make_unique<Impl>(connection_options(options));
            impl->opener = std::make_unique<TCPConnector>(std::move(master), std::move(options),
                                                          impl->peers);
            return std::shared_ptr<TCPTransport>(new TCPTransport(std::move(impl)));
        }

        TCPTransport::~TCPTransport()
        {
            stop();
        }

        TransportResult TCPTransport::start(TransportEvents& events)
        {
            return impl_->lifecycle.start(
                [&impl = *impl_, &events]
                {
                    return impl.open(events);
                });
        }

        void TCPTransport::stop() noexcept
        {
            impl_->lifecycle.stop(
                [&impl = *impl_]
                {
                    impl.close();
                });
        }

        SendStatus TCPTransport::send(PeerID peer, MessageType type,
                                      SushiRuntime::span<const std::byte> payload)
        {
            if (!impl_->lifecycle.is_running())
                return SendStatus::Stopped;
            const std::shared_ptr<PeerConnection> connection = impl_->peers.find(peer);
            if (connection == nullptr)
                return SendStatus::UnknownPeer;
            return connection->send(type, payload);
        }

        SendStatus TCPTransport::send_stream(PeerID peer, std::unique_ptr<FrameSource> source)
        {
            if (!impl_->lifecycle.is_running())
            {
                source.reset();
                return SendStatus::Stopped;
            }
            const std::shared_ptr<PeerConnection> connection = impl_->peers.find(peer);
            if (connection == nullptr)
            {
                source.reset();
                return SendStatus::UnknownPeer;
            }
            return connection->send_stream(std::move(source));
        }

        void TCPTransport::close_peer(PeerID peer) noexcept
        {
            const std::shared_ptr<PeerConnection> connection = impl_->peers.find(peer);
            if (connection != nullptr)
                connection->close();
        }

        TransportStatistics TCPTransport::statistics() const noexcept
        {
            return impl_->peers.totals();
        }

        Endpoint TCPTransport::local_endpoint() const
        {
            return impl_->listening_on;
        }
    } // namespace Distributed
} // namespace SushiRuntime
