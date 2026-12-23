/**************************************************************************/
/* tcp_transport.hpp                                                      */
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
 * @file tcp_transport.hpp
 * @brief Declares TCPTransport, the Transport that carries frames over TCP.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <memory>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/distributed/shared_secret.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Holds the settings of a master-side TCP transport; moved into make_master().
         */
        struct TCPMasterOptions
        {
            /**
             * @brief Holds the address to listen on; port 0 takes any free port.
             *
             * The default reaches this machine only. `0.0.0.0`, `::` or an interface address
             * must be written out, and start() then requires a secret.
             */
            Endpoint bind{"127.0.0.1", 0};

            /**
             * @brief Holds the key both ends of a connection prove they know.
             *
             * An empty one proves nothing and leaves the frames unsealed. start() refuses it
             * unless the bind host is a loopback address or `localhost`.
             */
            SharedSecret secret;

            /** @brief Bounds the time a new connection has to prove the secret; 1 ms at least. */
            std::chrono::milliseconds handshake_timeout{5000};

            /** @brief Holds the number of pending connections the OS may queue. */
            int backlog = 16;

            /** @brief Caps the workers that have proved the secret; one above it is refused. */
            std::size_t max_peers = 64;

            /**
             * @brief Caps the connections that have proved nothing yet, apart from max_peers.
             *
             * One that arrives above the cap takes the place of the oldest connection of the
             * address that holds the most.
             */
            std::size_t max_unproved_peers = 32;

            /** @brief Caps the control frames queued per peer; send() then returns QueueFull. */
            std::size_t control_queue_frames = 4096;

            /** @brief Closes a peer whose socket takes no byte for this long; match liveness. */
            std::chrono::milliseconds write_idle_timeout{5000};
        };

        /**
         * @brief Holds the settings of a worker-side TCP transport; moved into make_worker().
         */
        struct TCPWorkerOptions
        {
            /**
             * @brief Holds the key both ends of a connection prove they know.
             *
             * An empty one proves nothing and leaves the frames unsealed. start() refuses it
             * unless the master's host is a loopback address or `localhost`.
             */
            SharedSecret secret;

            /** @brief Bounds the time a new connection has to prove the secret; 1 ms at least. */
            std::chrono::milliseconds handshake_timeout{5000};

            /** @brief Bounds one connection attempt to one resolved address. */
            std::chrono::milliseconds attempt_timeout{3000};

            /** @brief Bounds the wait for the first connection; 0 waits without a limit. */
            std::chrono::seconds connect_timeout{60};

            /** @brief Connects again after the master is lost; false ends at the first loss. */
            bool reconnect = true;

            /** @brief Holds the wait before the second attempt; it doubles up to the ceiling. */
            std::chrono::milliseconds backoff_initial{100};

            /** @brief Holds the longest wait between two attempts. */
            std::chrono::milliseconds backoff_ceiling{5000};

            /** @brief Caps the control frames queued for the master. */
            std::size_t control_queue_frames = 4096;

            /** @brief Closes the connection when the socket takes no byte for this long. */
            std::chrono::milliseconds write_idle_timeout{5000};
        };

        /**
         * @brief Carries frames over TCP: one thread proves connections, two serve each peer.
         *
         * A worker connects again after each loss while reconnect is set. The reader thread of
         * a peer makes its events, and with a secret its frames travel encrypted.
         * @see modules/extension/distributed/README.md
         */
        class SUSHIRUNTIME_API TCPTransport final : public Transport
        {
            public:
                /**
                 * @brief Creates a master endpoint; nothing is bound until start().
                 * @return Never null.
                 */
                [[nodiscard]] static std::shared_ptr<TCPTransport> make_master(
                    TCPMasterOptions options = TCPMasterOptions());

                /**
                 * @brief Creates a worker endpoint; nothing connects until start().
                 * @param master Host name or address and port; resolved again on every attempt.
                 * @return Never null.
                 */
                [[nodiscard]] static std::shared_ptr<TCPTransport> make_worker(
                    Endpoint master, TCPWorkerOptions options = TCPWorkerOptions());

                /** @brief Stops the transport and closes its sockets. */
                ~TCPTransport() override;

                TCPTransport(const TCPTransport&) = delete;
                TCPTransport& operator=(const TCPTransport&) = delete;
                TCPTransport(TCPTransport&&) = delete;
                TCPTransport& operator=(TCPTransport&&) = delete;

                /**
                 * @brief Binds and listens, or starts the connector; see Transport::start().
                 * @return SecretMissing for an empty secret on an address that needs one, or
                 *         InvalidArgument for an option out of its range.
                 */
                [[nodiscard]] TransportResult start(TransportEvents& events) override;

                /** @brief Closes the listener and every connection and joins every thread. */
                void stop() noexcept override;

                /** @brief Queues a control frame on the peer's outbox. */
                [[nodiscard]] SendStatus send(PeerID peer, MessageType type,
                                              SushiRuntime::span<const std::byte> payload) override;

                /** @brief Adds a stream to the peer's outbox. */
                [[nodiscard]] SendStatus send_stream(PeerID peer,
                                                     std::unique_ptr<FrameSource> source) override;

                /** @brief Closes one connection; queued control frames get one second to leave. */
                void close_peer(PeerID peer) noexcept override;

                /** @brief Returns the bytes read from and written to every socket. */
                [[nodiscard]] TransportStatistics statistics() const noexcept override;

                /**
                 * @brief Returns the address and the port a master listens on.
                 * @return An empty endpoint before start() has returned Ok, and for a worker.
                 */
                [[nodiscard]] Endpoint local_endpoint() const;

            private:
                struct Impl;

                /** @brief Wraps the state a factory built. */
                explicit TCPTransport(std::unique_ptr<Impl> impl) noexcept;

                /** @brief Holds the role, the options, the peer table and the threads. */
                std::unique_ptr<Impl> impl_;
        };

    } // namespace Distributed
} // namespace SushiRuntime
