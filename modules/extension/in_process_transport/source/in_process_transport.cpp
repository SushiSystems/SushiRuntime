/**************************************************************************/
/* in_process_transport.cpp                                               */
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
 * @file in_process_transport.cpp
 * @brief Defines InProcessTransport over one endpoint and its lifecycle.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#include <SushiRuntime/in_process_transport/in_process_transport.hpp>

#include <string>
#include <utility>

#include <SushiRuntime/transport/transport_lifecycle.hpp>

#include "in_process_endpoint.hpp"
#include "in_process_fabric_state.hpp"
#include "master_search.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Names the endpoint a started master reports where TCP reports a port. */
            constexpr const char* K_MASTER_ENDPOINT_NAME = "in-process";
        } // namespace

        /**
         * @brief Holds one endpoint, what its factory set and its lifecycle.
         */
        struct InProcessTransport::Impl
        {
            /** @brief Builds the state over an endpoint that is not open. */
            explicit Impl(std::shared_ptr<InProcessEndpoint> served) : endpoint(std::move(served))
            {

            }

            /// @brief Holds the connections and their pump.
            const std::shared_ptr<InProcessEndpoint> endpoint;

            /// @brief What start() answers with; set by a master's factory.
            std::string bound_name;

            /// @brief The fabric's index of a worker endpoint; 0 on the master.
            std::size_t worker_index = 0;

            /// @brief Runs at the end of each pump round; set by a worker's factory.
            TransportDrive::Round after_round;

            /// @brief Lets the endpoint open once and close once.
            TransportLifecycle lifecycle{"the in-process endpoint"};
        };

        InProcessTransport::InProcessTransport(std::shared_ptr<Impl> impl) noexcept
            : impl_(std::move(impl))
        {

        }

        std::shared_ptr<InProcessTransport> InProcessTransport::make_master(
            InProcessFabric& fabric, InProcessMasterOptions options,
            std::unique_ptr<TransportDrive> drive)
        {
            const std::shared_ptr<InProcessEndpoint> endpoint = std::make_shared<InProcessEndpoint>(
                fabric.impl_->faults, LinkSide::Master, options.control_queue_frames,
                std::move(drive));
            fabric.impl_->registry->attach_master(endpoint);

            std::shared_ptr<Impl> impl = std::make_shared<Impl>(endpoint);
            impl->bound_name = K_MASTER_ENDPOINT_NAME;
            return std::shared_ptr<InProcessTransport>(new InProcessTransport(std::move(impl)));
        }

        std::shared_ptr<InProcessTransport> InProcessTransport::make_worker(
            InProcessFabric& fabric, InProcessWorkerOptions options,
            std::unique_ptr<TransportDrive> drive)
        {
            const std::shared_ptr<InProcessEndpoint> endpoint = std::make_shared<InProcessEndpoint>(
                fabric.impl_->faults, LinkSide::Worker, options.control_queue_frames,
                std::move(drive));

            std::shared_ptr<Impl> impl = std::make_shared<Impl>(endpoint);
            impl->worker_index = fabric.impl_->registry->attach_worker(endpoint);
            impl->after_round =
                [search = std::make_shared<MasterSearch>(fabric.impl_->registry,
                                                         fabric.impl_->faults, *endpoint,
                                                         impl->worker_index, options)]
                {
                    search->keep_connected();
                };
            return std::shared_ptr<InProcessTransport>(new InProcessTransport(std::move(impl)));
        }

        InProcessTransport::~InProcessTransport()
        {
            stop();
        }

        TransportResult InProcessTransport::start(TransportEvents& events)
        {
            return impl_->lifecycle.start(
                [&impl = *impl_, &events]
                {
                    const Result<void> opened = impl.endpoint->open(events, impl.after_round);
                    return opened ? TransportResult{TransportStatus::Ok, impl.bound_name}
                                  : TransportResult{TransportStatus::Failed,
                                                    opened.error().message};
                });
        }

        void InProcessTransport::stop() noexcept
        {
            impl_->lifecycle.stop(
                [&endpoint = *impl_->endpoint]
                {
                    endpoint.close();
                });
        }

        SendStatus InProcessTransport::send(PeerID peer, MessageType type,
                                            SushiRuntime::span<const std::byte> payload)
        {
            if (!impl_->lifecycle.is_running())
                return SendStatus::Stopped;
            return impl_->endpoint->send(peer, type, payload);
        }

        SendStatus InProcessTransport::send_stream(PeerID peer,
                                                   std::unique_ptr<FrameSource> source)
        {
            if (!impl_->lifecycle.is_running())
            {
                source.reset();
                return SendStatus::Stopped;
            }
            return impl_->endpoint->send_stream(peer, std::move(source));
        }

        void InProcessTransport::close_peer(PeerID peer) noexcept
        {
            impl_->endpoint->close_peer(peer);
        }

        TransportStatistics InProcessTransport::statistics() const noexcept
        {
            return impl_->endpoint->statistics();
        }

        std::size_t InProcessTransport::worker_index() const noexcept
        {
            return impl_->worker_index;
        }
    } // namespace Distributed
} // namespace SushiRuntime
