/**************************************************************************/
/* master_search.cpp                                                      */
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
 * @file master_search.cpp
 * @brief Defines MasterSearch: the attempt that is due and what follows it.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#include "master_search.hpp"

#include <utility>

#include "endpoint_registry.hpp"
#include "frame_faults.hpp"
#include "in_process_endpoint.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns the limits of a worker whose waits all last reconnect_delay. */
            ConnectScheduleOptions schedule_options(const InProcessWorkerOptions& options)
            {
                ConnectScheduleOptions limits;
                limits.connect_timeout = options.connect_timeout;
                limits.reconnect = options.reconnect;
                limits.backoff_initial = options.reconnect_delay;
                limits.backoff_ceiling = options.reconnect_delay;
                return limits;
            }
        } // namespace

        MasterSearch::MasterSearch(std::shared_ptr<const EndpointRegistry> registry,
                                   std::shared_ptr<const FrameFaults> faults,
                                   InProcessEndpoint& endpoint, std::size_t worker_index,
                                   const InProcessWorkerOptions& options)
            : registry_(std::move(registry)), faults_(std::move(faults)), endpoint_(endpoint),
              worker_index_(worker_index), limits_(schedule_options(options))
        {

        }

        void MasterSearch::keep_connected()
        {
            if (is_over_)
                return;
            if (!schedule_.has_value())
                schedule_.emplace(limits_, endpoint_.now());
            if (is_connected_ && !endpoint_.has_connection())
                plan_after_loss();
            if (is_over_ || is_connected_ || endpoint_.now() < next_attempt_ns_)
                return;

            if (!reach_master())
            {
                plan(schedule_->on_failed(endpoint_.now()),
                     "in-process worker " + std::to_string(worker_index_) +
                         " found no running master endpoint in " +
                         std::to_string(limits_.connect_timeout.count()) + " ms");
                return;
            }
            schedule_->on_connected(endpoint_.now());
            is_connected_ = true;
            // A connection event that threw has ended the connection it announced.
            if (!endpoint_.has_connection())
                plan_after_loss();
        }

        bool MasterSearch::reach_master()
        {
            if (faults_->is_cut(worker_index_))
                return false;
            const std::shared_ptr<InProcessEndpoint> master = registry_->master();
            return master != nullptr && endpoint_.connect_to(*master, worker_index_);
        }

        void MasterSearch::plan_after_loss()
        {
            is_connected_ = false;
            plan(schedule_->on_lost(endpoint_.now()),
                 "the connection to the in-process master ended and reconnecting is off");
        }

        void MasterSearch::plan(const std::optional<std::chrono::milliseconds>& wait,
                                const std::string& cause)
        {
            if (!wait.has_value())
            {
                is_over_ = true;
                endpoint_.abandon(cause);
                return;
            }
            const std::chrono::nanoseconds delay(*wait);
            next_attempt_ns_ = endpoint_.now() + static_cast<std::uint64_t>(delay.count());
            endpoint_.wake_at(next_attempt_ns_);
        }
    } // namespace Distributed
} // namespace SushiRuntime
