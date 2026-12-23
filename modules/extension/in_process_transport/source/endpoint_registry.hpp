/**************************************************************************/
/* endpoint_registry.hpp                                                  */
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
 * @file endpoint_registry.hpp
 * @brief Declares EndpointRegistry, which knows the endpoints attached to one fabric.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#pragma once

#include <cstddef>
#include <memory>
#include <mutex>
#include <vector>

namespace SushiRuntime
{
    namespace Distributed
    {
        class InProcessEndpoint;

        /**
         * @brief Holds one master endpoint and the worker endpoints in the order they were made.
         *
         * It holds them weakly, so an endpoint ends with its transport. Any thread may call any
         * member; the mutex is never held across a call into an endpoint.
         */
        class EndpointRegistry final
        {
            public:
                /** @brief Builds an empty registry. */
                EndpointRegistry() = default;

                EndpointRegistry(const EndpointRegistry&) = delete;
                EndpointRegistry& operator=(const EndpointRegistry&) = delete;
                EndpointRegistry(EndpointRegistry&&) = delete;
                EndpointRegistry& operator=(EndpointRegistry&&) = delete;

                /** @brief Names the master endpoint, replacing the one before. */
                void attach_master(const std::shared_ptr<InProcessEndpoint>& endpoint);

                /** @brief Adds a worker endpoint; returns its index. */
                [[nodiscard]] std::size_t
                attach_worker(const std::shared_ptr<InProcessEndpoint>& endpoint);

                /** @brief Returns the master endpoint, or null when none lives. */
                [[nodiscard]] std::shared_ptr<InProcessEndpoint> master() const;

                /** @brief Returns the number of worker endpoints that were ever attached. */
                [[nodiscard]] std::size_t worker_count() const;

                /** @brief Returns every endpoint that lives, the master first. */
                [[nodiscard]] std::vector<std::shared_ptr<InProcessEndpoint>> endpoints() const;

            private:
                /// @brief Guards both members below.
                mutable std::mutex mutex_;

                /// @brief The master endpoint, while one lives.
                std::weak_ptr<InProcessEndpoint> master_;

                /// @brief The worker endpoints by their index.
                std::vector<std::weak_ptr<InProcessEndpoint>> workers_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
