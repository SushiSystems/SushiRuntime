/**************************************************************************/
/* in_process_fabric.cpp                                                  */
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
 * @file in_process_fabric.cpp
 * @brief Defines InProcessFabric over its registry of endpoints and its frame faults.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#include <SushiRuntime/in_process_transport/in_process_fabric.hpp>

#include <utility>

#include "in_process_endpoint.hpp"
#include "in_process_fabric_state.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        InProcessFabric::InProcessFabric() : impl_(std::make_shared<Impl>())
        {

        }

        InProcessFabric::~InProcessFabric() = default;

        std::size_t InProcessFabric::worker_count() const
        {
            return impl_->registry->worker_count();
        }

        void InProcessFabric::set_fault_policy(FaultPolicy policy)
        {
            impl_->faults->set_policy(std::move(policy));
        }

        void InProcessFabric::flush_held(std::uint64_t shuffle_seed)
        {
            impl_->faults->release_held(shuffle_seed);
        }

        void InProcessFabric::wake_all()
        {
            for (const std::shared_ptr<InProcessEndpoint>& endpoint : impl_->registry->endpoints())
                endpoint->wake();
        }

        std::size_t InProcessFabric::held_count() const
        {
            return impl_->faults->held_count();
        }

        void InProcessFabric::set_partitioned(std::size_t worker_index, bool partitioned)
        {
            if (worker_index < impl_->registry->worker_count())
                impl_->faults->set_cut(worker_index, partitioned);
        }
    } // namespace Distributed
} // namespace SushiRuntime
