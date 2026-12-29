/**************************************************************************/
/* test_sycl_kernel_support.cpp                                           */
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
 * @file test_sycl_kernel_support.cpp
 * @brief Tests SYCLKernelSupport on the machine against a kernel of the test's own.
 * @author Mustafa Garip
 * @see tests/platform/topology/README.md
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/topology/sycl_device_enumerator.hpp>
#include <SushiRuntime/topology/sycl_kernel_support.hpp>

using namespace SushiRuntime::Internal::Topology;

namespace TestSupport
{
    /** @brief Names the kernel this test launches. */
    class KernelSupportOracle;
} // namespace TestSupport

namespace
{
    /** @brief Returns whether a kernel that writes one word gives it back on a device. */
    bool writes_a_word(const sycl::device& device)
    {
        try
        {
            sycl::queue queue(device, sycl::property::queue::in_order());
            int* word = sycl::malloc_device<int>(1, queue);
            queue.single_task<TestSupport::KernelSupportOracle>([word] { *word = 42; });
            int read = 0;
            queue.memcpy(&read, word, sizeof(read)).wait_and_throw();
            sycl::free(word, queue);
            return read == 42;
        }
        catch (const sycl::exception&)
        {
            return false;
        }
    }

    /** @brief Names the devices of @p listed that SYCLKernelSupport says run kernels. */
    std::vector<std::string> devices_said_to_run(const std::vector<DeviceDescriptor>& listed)
    {
        SYCLKernelSupport kernels;
        std::vector<std::string> names;
        for (const DeviceDescriptor& device : listed)
        {
            if (kernels.runs_kernels(device))
                names.push_back(device.name);
        }
        return names;
    }

    /** @brief Names the devices of @p listed on which a kernel launched and wrote its word. */
    std::vector<std::string> devices_that_ran(const std::vector<DeviceDescriptor>& listed)
    {
        const std::vector<sycl::device> devices = sycl_devices();
        std::vector<std::string> names;
        for (const DeviceDescriptor& device : listed)
        {
            if (writes_a_word(devices[device.id]))
                names.push_back(device.name);
        }
        return names;
    }
} // namespace

/** @brief Tests that the answer for each device is whether a kernel really runs there. */
TEST(Medium_SYCLKernelSupport, ADeviceRunsKernelsExactlyWhenOneLaunches)
{
    SYCLDeviceEnumerator enumerator;
    const std::vector<DeviceDescriptor> listed = enumerator.enumerate().value();
    EXPECT_EQ(devices_said_to_run(listed), devices_that_ran(listed));
}
