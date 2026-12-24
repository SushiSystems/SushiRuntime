/**************************************************************************/
/* test_sycl_usm_source.cpp                                               */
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
 * @file test_sycl_usm_source.cpp
 * @brief Tests the SYCL USMSource: the USMSource contract, and its copies on a CPU device.
 * @see tests/platform/memory/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <future>
#include <memory>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/memory/sycl_queues.hpp>
#include <SushiRuntime/memory/sycl_usm_source.hpp>
#include <SushiRuntime/memory/usm_request.hpp>
#include <SushiRuntime/sycl/sycl_compat.hpp>

#include "support/runtime_environment.hpp"
#include "support/usm_source_contract.hpp"

using SushiRuntime::Detail::enqueue_host_task;
using SushiRuntime::Internal::Memory::make_sycl_queues;
using SushiRuntime::Internal::Memory::make_sycl_usm_source;
using SushiRuntime::Internal::Memory::USMKind;
using SushiRuntime::Internal::Memory::USMRequest;
using SushiRuntime::Internal::Memory::USMSource;

namespace
{
    /** @brief Makes the source the contract runs on: the program's one queue. */
    struct SYCLSourceMaker
    {
        /** @brief Returns a SYCL source over the program's queue. */
        static std::unique_ptr<USMSource> make()
        {
            return make_sycl_usm_source(make_sycl_queues(
                std::vector<sycl::queue>{TestSupport::RuntimeEnvironment::queue()}));
        }
    };

    /** @brief Runs a case once per kind of USM a CPU device hands out for its kernels. */
    class Medium_SYCLUSMSourceOnACPUDevice : public ::testing::TestWithParam<USMKind>
    {
    };
} // namespace

/**
 * @brief Tests that a copy on a CPU device ends while the device's queue is held, since the
 *        calling thread makes it.
 */
TEST_P(Medium_SYCLUSMSourceOnACPUDevice, RegressionACopyWaitsForNothingOnTheQueue)
{
    const std::vector<sycl::device> devices =
        sycl::device::get_devices(sycl::info::device_type::cpu);
    if (devices.empty())
        GTEST_SKIP() << "SYCL reports no CPU device.";
    sycl::queue queue(devices.front(), sycl::property::queue::in_order());
    const std::unique_ptr<USMSource> source =
        make_sycl_usm_source(make_sycl_queues(std::vector<sycl::queue>{queue}));
    const std::vector<std::byte> written(64, std::byte{0x3C});
    std::vector<std::byte> back(written.size());
    void* const allocation = source->allocate(USMRequest{GetParam(), written.size(), 0, 0});
    ASSERT_NE(allocation, nullptr);
    std::promise<void> released;
    const std::shared_future<void> release = released.get_future().share();
    sycl::event held = queue.submit([release](sycl::handler& handler)
                                    { enqueue_host_task(handler, [release] { release.wait(); }); });

    std::future<void> copies = std::async(std::launch::async, [&]
    {
        source->copy(allocation, written.data(), written.size(), 0);
        source->copy(back.data(), allocation, back.size(), 0);
    });
    const std::future_status status = copies.wait_for(std::chrono::seconds(2));
    released.set_value();
    copies.get();
    held.wait();

    EXPECT_EQ(status, std::future_status::ready) << "the copy waited for the held queue";
    EXPECT_EQ(back, written);
    source->free(allocation, 0);
}

INSTANTIATE_TEST_SUITE_P(Kinds, Medium_SYCLUSMSourceOnACPUDevice,
                         ::testing::Values(USMKind::Shared, USMKind::Device));

namespace TestSupport
{
    /** @brief Runs the USMSource contract on the device, the boundary the host source stands in for. */
    INSTANTIATE_TYPED_TEST_SUITE_P(Medium_SYCLUSMSource, USMSourceContract, ::SYCLSourceMaker, );
} // namespace TestSupport
