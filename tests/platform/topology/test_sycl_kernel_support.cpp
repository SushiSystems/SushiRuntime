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

    /** @brief Names the first device on which the answer and the launch disagree, or returns nothing. */
    std::string first_disagreement()
    {
        SYCLDeviceEnumerator enumerator;
        SYCLKernelSupport kernels;
        const std::vector<sycl::device> devices = sycl_devices();
        const std::vector<DeviceDescriptor> listed = enumerator.enumerate().value();
        for (const DeviceDescriptor& device : listed)
        {
            if (kernels.runs_kernels(device) != writes_a_word(devices[device.id]))
                return device.name;
        }
        return {};
    }
} // namespace

/** @brief Tests that the answer for each device is whether a kernel really runs there. */
TEST(Medium_SYCLKernelSupport, ADeviceRunsKernelsExactlyWhenOneLaunches)
{
    EXPECT_EQ(first_disagreement(), "");
}
