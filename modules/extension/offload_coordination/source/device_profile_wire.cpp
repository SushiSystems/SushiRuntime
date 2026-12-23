/**************************************************************************/
/* device_profile_wire.cpp                                                */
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
 * @file device_profile_wire.cpp
 * @brief Defines how REGISTER carries a device's static profile.
 * @see modules/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/offload_coordination/device_profile_wire.hpp>

#include <SushiRuntime/device_profile/default_profile.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        Wire::WorkerDeviceProfile
        reported_profile(const Internal::Coherence::DeviceProfile& profile)
        {
            Wire::WorkerDeviceProfile reported;
            reported.capacity_bytes = profile.capacity_bytes;
            reported.reserve_bytes = profile.reserve_bytes;
            reported.memory_bandwidth = profile.memory_bandwidth;
            reported.base_throughput = profile.base_throughput;
            reported.throughputs.reserve(profile.throughputs.size());
            for (const auto& [kind, rate] : profile.throughputs)
                reported.throughputs.push_back(Wire::WorkerThroughput{kind.value, rate});
            reported.power_watts = profile.power_watts;
            return reported;
        }

        Internal::Coherence::DeviceProfile profile_of(const DeviceFacts& device,
                                                      const Wire::WorkerDeviceProfile& reported)
        {
            if (reported.is_empty())
                return Internal::Coherence::default_profile(device.kind, device.memory_bytes);
            Internal::Coherence::DeviceProfile profile;
            profile.capacity_bytes = reported.capacity_bytes;
            profile.reserve_bytes = reported.reserve_bytes;
            profile.memory_bandwidth = reported.memory_bandwidth;
            profile.base_throughput = reported.base_throughput;
            for (const Wire::WorkerThroughput& throughput : reported.throughputs)
                profile.throughputs[OperationKind(throughput.kind)] = throughput.operations_per_second;
            profile.power_watts = reported.power_watts;
            return profile;
        }
    } // namespace Distributed
} // namespace SushiRuntime
