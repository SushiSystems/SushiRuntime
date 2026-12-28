/**************************************************************************/
/* test_step_machinery.cpp                                                */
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
 * @file test_step_machinery.cpp
 * @brief Tests the check StepMachinery makes, before each step, of a window the host states whole.
 * @see tests/surface/api/detail/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <memory>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/device_index.hpp>
#include <SushiRuntime/api/data/residency.hpp>
#include <SushiRuntime/api/detail/device_fault.hpp>
#include <SushiRuntime/api/detail/emit_dynamic.hpp>
#include <SushiRuntime/api/detail/step_machinery.hpp>
#include <SushiRuntime/api/vocabulary/dynamic.hpp>
#include <SushiRuntime/api/vocabulary/late_count.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/region/liveness.hpp>

#include "description_runner.hpp"
#include "support/host_runtime.hpp"

using namespace SushiRuntime;

namespace
{
    /** @brief Counts the elements every window here must fit. */
    constexpr std::size_t K_CAPACITY = 8;

    /** @brief Returns the fault record after the hooks of one step of a node with @p window ran. */
    std::vector<std::uint32_t> fault_of_a_step(Dynamic window)
    {
        std::vector<std::uint32_t> fault(Detail::K_DEVICE_FAULT_WORDS, 0);
        static_cast<void>(Testing::bound_controls(std::move(window), K_CAPACITY, fault.data()));
        return fault;
    }

    /** @brief Returns a window of @p count elements from @p base, both stated by the host. */
    Dynamic host_window(std::size_t base, std::size_t count)
    {
        return sized(
                   [count]
                   {
                       return count;
                   })
            .based_at(
                [base]
                {
                    return base;
                });
    }

    /** @brief Returns a count of at most K_CAPACITY that a provider gives. */
    LateCount provided_count()
    {
        return LateCount::from_host(K_CAPACITY,
                                    []
                                    {
                                        return std::size_t{1};
                                    });
    }
} // namespace

/** @brief Fixture of the test whose window has a device slot, which needs a buffer. */
class Small_StepMachinerySlots : public TestSupport::HostRuntimeTest
{
};

/**
 * @brief Tests that a host window past its capacity is recorded with its base, count and capacity.
 */
TEST(Small_StepMachinery, AHostWindowPastItsCapacityIsAFaultOfTheStep)
{
    EXPECT_EQ(fault_of_a_step(host_window(6, 3)),
              (std::vector<std::uint32_t>{Detail::K_DEVICE_FAULT_WINDOW, 6u, 3u, 8u}));
}

/** @brief Tests that a host window that ends at its capacity is no fault. */
TEST(Small_StepMachinery, AHostWindowThatFitsIsNoFault)
{
    EXPECT_EQ(fault_of_a_step(host_window(5, 3))[0], Detail::K_DEVICE_FAULT_NONE);
}

/** @brief Tests that the window of a node the step turns off is not checked. */
TEST(Small_StepMachinery, AWindowOfADisabledNodeIsNoFault)
{
    Dynamic window = host_window(6, 3);
    window.when(
        []
        {
            return false;
        });

    EXPECT_EQ(fault_of_a_step(std::move(window))[0], Detail::K_DEVICE_FAULT_NONE);
}

/** @brief Tests that a window whose count the device writes is left for the kernel to check. */
TEST_F(Small_StepMachinerySlots, AWindowWithADeviceSlotIsLeftToItsKernel)
{
    const Buffer<std::uint32_t> counter =
        runtime().buffer<std::uint32_t>(1, DeviceIndex{0}, Residency::Host).value();
    Dynamic window = sized_from_device(counter).based_at(
        []
        {
            return std::size_t{K_CAPACITY + 1};
        });

    EXPECT_EQ(fault_of_a_step(std::move(window))[0], Detail::K_DEVICE_FAULT_NONE);
}

/** @brief Tests that a window a provider sizes makes every step ask the caller. */
TEST(Small_StepMachinery, AWindowWithAProviderAsksTheCaller)
{
    Detail::StepMachinery steps;
    std::vector<std::uint32_t> fault(Detail::K_DEVICE_FAULT_WORDS, 0);
    Dynamic window = host_window(0, 1);
    std::vector<BufferRegion> reads;
    std::vector<LivenessObserver> lives;
    auto controls = Detail::make_late_bindings(window, reads, lives);

    steps.register_binding_updater(std::move(controls), std::move(window), K_CAPACITY,
                                   fault.data());

    EXPECT_TRUE(steps.asks_provider({}));
}

/** @brief Tests that a count a provider gives asks it only while no value stands in for it. */
TEST(Small_StepMachinery, ACountAsksItsProviderUnlessAValueIsGiven)
{
    const LateCount count = provided_count();
    Detail::StepMachinery steps;

    steps.register_host_count(count);

    EXPECT_TRUE(steps.asks_provider({}));
    EXPECT_FALSE(steps.asks_provider({{count, 2}}));
    EXPECT_TRUE(steps.asks_provider({{provided_count(), 2}})) << "the value of another count";
}

/** @brief Tests that a fixed count asks nobody. */
TEST(Small_StepMachinery, AFixedCountAsksNobody)
{
    Detail::StepMachinery steps;

    steps.register_host_count(LateCount::fixed(K_CAPACITY));

    EXPECT_FALSE(steps.asks_provider({}));
}

/** @brief Tests that a machinery asks what one it drives asks. */
TEST(Small_StepMachinery, AMachineryAsksTheProvidersOfTheOnesItDrives)
{
    Detail::StepMachinery region;
    region.register_host_count(provided_count());
    Detail::StepMachinery steps;

    steps.aggregate_from(region);

    EXPECT_TRUE(steps.asks_provider({}));
}
