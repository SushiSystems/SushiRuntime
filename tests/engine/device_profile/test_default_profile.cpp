/**************************************************************************/
/* test_default_profile.cpp                                               */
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
 * @file test_default_profile.cpp
 * @brief Tests that default_profile() gives each device kind its fixed rates and the memory it was told.
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/device_profile/default_profile.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Coherence;

namespace
{
    TEST(Small_DefaultProfile, AGpuIsPricedFasterThanACpuAndKeepsItsMemory)
    {
        const DeviceProfile gpu = default_profile(DeviceKind::GPU, 4096);
        const DeviceProfile cpu = default_profile(DeviceKind::CPU, 4096);
        EXPECT_EQ(gpu.capacity_bytes, 4096u);
        EXPECT_GT(gpu.base_throughput, cpu.base_throughput);
        EXPECT_GT(gpu.memory_bandwidth, 0.0);
    }
} // namespace
