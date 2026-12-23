/**************************************************************************/
/* endpoint_registry.cpp                                                  */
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
 * @file endpoint_registry.cpp
 * @brief Defines EndpointRegistry over weak references and one mutex.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#include "endpoint_registry.hpp"

#include <utility>

namespace SushiRuntime
{
    namespace Distributed
    {
        void EndpointRegistry::attach_master(const std::shared_ptr<InProcessEndpoint>& endpoint)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            master_ = endpoint;
        }

        std::size_t
        EndpointRegistry::attach_worker(const std::shared_ptr<InProcessEndpoint>& endpoint)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            workers_.push_back(endpoint);
            return workers_.size() - 1;
        }

        std::shared_ptr<InProcessEndpoint> EndpointRegistry::master() const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            return master_.lock();
        }

        std::size_t EndpointRegistry::worker_count() const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            return workers_.size();
        }

        std::vector<std::shared_ptr<InProcessEndpoint>> EndpointRegistry::endpoints() const
        {
            std::vector<std::shared_ptr<InProcessEndpoint>> living;
            std::lock_guard<std::mutex> lock(mutex_);
            if (std::shared_ptr<InProcessEndpoint> master = master_.lock())
                living.push_back(std::move(master));
            for (const std::weak_ptr<InProcessEndpoint>& worker : workers_)
                if (std::shared_ptr<InProcessEndpoint> held = worker.lock())
                    living.push_back(std::move(held));
            return living;
        }
    } // namespace Distributed
} // namespace SushiRuntime
