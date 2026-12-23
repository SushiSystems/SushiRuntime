/**************************************************************************/
/* in_process_transport.hpp                                               */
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
 * @file in_process_transport.hpp
 * @brief Declares InProcessTransport, a transport inside one process.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/in_process_transport/in_process_fabric.hpp>
#include <SushiRuntime/in_process_transport/thread_drive.hpp>
#include <SushiRuntime/in_process_transport/transport_drive.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Holds the settings of a master endpoint on a fabric.
         */
        struct InProcessMasterOptions
        {
            /**
             * @brief Caps the control frames queued per peer; send() then returns QueueFull.
             *
             * A cap of 0 refuses every control frame.
             */
            std::size_t control_queue_frames = 4096;
        };

        /**
         * @brief Holds the settings of a worker endpoint on a fabric.
         */
        struct InProcessWorkerOptions
        {
            /** @brief Connects again after the master closes the peer or stops. */
            bool reconnect = true;

            /** @brief Holds the wait before a connection attempt is repeated. */
            std::chrono::milliseconds reconnect_delay{1};

            /** @brief Bounds the wait for a started master; 0 waits without a limit. */
            std::chrono::milliseconds connect_timeout{0};

            /**
             * @brief Caps the control frames queued for the master; send() then returns QueueFull.
             *
             * A cap of 0 refuses every control frame.
             */
            std::size_t control_queue_frames = 4096;
        };

        /**
         * @brief Attaches one endpoint to an InProcessFabric and keeps the Transport contract.
         *
         * Its drive runs the pump rounds that deliver frames and make events. A worker connects
         * once both endpoints are started, and each connection is a new PeerID on both sides.
         * Both ends are in one process, so none proves a secret and no frame is sealed.
         */
        class SUSHIRUNTIME_API InProcessTransport final : public Transport
        {
            public:
                /**
                 * @brief Creates the master endpoint of a fabric.
                 * @param drive Runs the pump rounds and times the endpoint; not null.
                 * @pre The fabric has no master endpoint yet.
                 * @return Never null.
                 */
                [[nodiscard]] static std::shared_ptr<InProcessTransport> make_master(
                    InProcessFabric& fabric,
                    InProcessMasterOptions options = InProcessMasterOptions(),
                    std::unique_ptr<TransportDrive> drive = std::make_unique<ThreadDrive>());

                /**
                 * @brief Creates a worker endpoint; the fabric gives it the next worker index.
                 * @param drive Runs the pump rounds and times the connection attempts; not null.
                 * @return Never null.
                 */
                [[nodiscard]] static std::shared_ptr<InProcessTransport> make_worker(
                    InProcessFabric& fabric,
                    InProcessWorkerOptions options = InProcessWorkerOptions(),
                    std::unique_ptr<TransportDrive> drive = std::make_unique<ThreadDrive>());

                /** @brief Stops the endpoint and detaches it from the fabric. */
                ~InProcessTransport() override;

                InProcessTransport(const InProcessTransport&) = delete;
                InProcessTransport& operator=(const InProcessTransport&) = delete;
                InProcessTransport(InProcessTransport&&) = delete;
                InProcessTransport& operator=(InProcessTransport&&) = delete;

                /** @brief Starts the drive; a worker then connects when the master runs. */
                [[nodiscard]] TransportResult start(TransportEvents& events) override;

                /** @brief Stops the drive and closes the endpoint's connections. */
                void stop() noexcept override;

                /** @brief Queues a control frame, which the fault policy sees as it leaves. */
                [[nodiscard]] SendStatus send(PeerID peer, MessageType type,
                                              SushiRuntime::span<const std::byte> payload) override;

                /** @brief Adds a stream the pump pulls one frame at a time. */
                [[nodiscard]] SendStatus send_stream(PeerID peer,
                                                     std::unique_ptr<FrameSource> source) override;

                /** @brief Closes one connection; the other end hears ClosedByPeer. */
                void close_peer(PeerID peer) noexcept override;

                /** @brief Returns the payload bytes moved, plus 12 per frame. */
                [[nodiscard]] TransportStatistics statistics() const noexcept override;

                /**
                 * @brief Returns the index the fabric gave this worker endpoint.
                 * @pre This is a worker endpoint.
                 */
                [[nodiscard]] std::size_t worker_index() const noexcept;

            private:
                struct Impl;

                /** @brief Wraps the state a factory built. */
                explicit InProcessTransport(std::shared_ptr<Impl> impl) noexcept;

                /** @brief Holds the endpoint, which the fabric knows by a weak reference. */
                std::shared_ptr<Impl> impl_;
        };

    } // namespace Distributed
} // namespace SushiRuntime
