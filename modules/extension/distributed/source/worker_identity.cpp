/**************************************************************************/
/* worker_identity.cpp                                                    */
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
 * @file worker_identity.cpp
 * @brief Defines describe_worker().
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#include "worker_identity.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>

#include <SushiRuntime/core/version.hpp>
#include <SushiRuntime/device_profile/cost_model.hpp>
#include <SushiRuntime/device_profile/device_profile.hpp>
#include <SushiRuntime/machine/device_facts.hpp>
#include <SushiRuntime/wire/worker_device_profile.hpp>
#include <SushiRuntime/offload_coordination/device_profile_wire.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        Wire::WorkerRegistration describe_worker(const WorkerAgentOptions& options,
                                                 const NodeFacts& topology,
                                                 const Internal::Coherence::CostModel* costs,
                                                 const KernelRegistry& kernels,
                                                 std::uint64_t cache_budget)
        {
            const std::size_t most_jobs = std::numeric_limits<std::uint32_t>::max();

            Wire::WorkerRegistration worker;
            worker.build_id = runtime_version_string();
            worker.facts = topology;
            worker.facts.name = options.name;
            worker.operations = kernels.known_ops();
            worker.max_jobs = static_cast<std::uint32_t>(std::min(options.max_jobs, most_jobs));
            worker.cache_budget = cache_budget;

            worker.profiles.reserve(topology.devices.size());
            for (const DeviceFacts& device : topology.devices)
            {
                const Internal::Coherence::DeviceProfile* const profile =
                    costs != nullptr ? costs->profile(device.key) : nullptr;
                worker.profiles.push_back(profile != nullptr ? reported_profile(*profile)
                                                             : Wire::WorkerDeviceProfile{});
            }
            return worker;
        }
    } // namespace Distributed
} // namespace SushiRuntime
