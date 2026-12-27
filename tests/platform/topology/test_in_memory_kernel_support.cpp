/**************************************************************************/
/* test_in_memory_kernel_support.cpp                                      */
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
 * @file test_in_memory_kernel_support.cpp
 * @brief Tests that InMemoryKernelSupport refuses the devices it was given and keeps what it was asked.
 * @author Mustafa Garip
 * @see tests/platform/topology/README.md
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/topology/in_memory_kernel_support.hpp>

using namespace SushiRuntime::Internal::Topology;

namespace
{
    /** @brief Returns a device with a name alone. */
    DeviceDescriptor named(const char* name)
    {
        DeviceDescriptor device;
        device.name = name;
        return device;
    }
} // namespace

/** @brief Tests that a device it was given has no kernels and every other one has. */
TEST(Small_InMemoryKernelSupport, OnlyTheNamedDevicesHaveNoKernels)
{
    InMemoryKernelSupport kernels({"gpu b"});

    EXPECT_TRUE(kernels.runs_kernels(named("gpu a")));
    EXPECT_FALSE(kernels.runs_kernels(named("gpu b")));
}

/** @brief Tests that it lists the devices it was asked about, in order. */
TEST(Small_InMemoryKernelSupport, ItKeepsTheDevicesItWasAskedAbout)
{
    InMemoryKernelSupport kernels;

    static_cast<void>(kernels.runs_kernels(named("gpu b")));
    static_cast<void>(kernels.runs_kernels(named("gpu a")));

    EXPECT_EQ(kernels.asked(), (std::vector<std::string>{"gpu b", "gpu a"}));
}
