/**************************************************************************/
/* test_device_profile_wire.cpp                                           */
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
 * @file test_device_profile_wire.cpp
 * @brief Tests that a device profile survives a HELLO and that a device with none gets the default of its kind.
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/device_profile/default_profile.hpp>
#include <SushiRuntime/offload_coordination/device_profile_wire.hpp>
#include <SushiRuntime/wire/worker_device_profile.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using namespace SushiRuntime::Internal::Coherence;

namespace
{
    TEST(Small_DeviceProfileWire, AReportedProfileComesBackWithEveryField)
    {
        DeviceProfile profile;
        profile.capacity_bytes = 100;
        profile.base_throughput = 7.0;
        profile.throughputs[OperationKind(3)] = 2.0;
        profile.power_watts = 9.0;
        const DeviceProfile back = profile_of(DeviceFacts{DeviceKind::GPU, "gpu", 100, DeviceKey{}}, reported_profile(profile));
        EXPECT_EQ(back.capacity_bytes, 100u);
        EXPECT_EQ(back.base_throughput, 7.0);
        EXPECT_EQ(back.throughputs.at(OperationKind(3)), 2.0);
        EXPECT_EQ(back.power_watts, profile.power_watts);
    }

    TEST(Small_DeviceProfileWire, ADeviceThatReportedNoProfileGetsTheDefaultOfItsKind)
    {
        const DeviceProfile profile = profile_of(
            DeviceFacts{DeviceKind::GPU, "gpu", 4096, DeviceKey{}}, Wire::WorkerDeviceProfile{});
        EXPECT_EQ(profile.base_throughput, default_profile(DeviceKind::GPU, 4096).base_throughput);
    }
} // namespace
