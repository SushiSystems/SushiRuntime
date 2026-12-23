/**************************************************************************/
/* test_device_pick.cpp                                                   */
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
 * @file test_device_pick.cpp
 * @brief Tests which parts pick_by_device() counts on the worker a plan placed them on.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <utility>

#include <gtest/gtest.h>

#include <SushiRuntime/handle/device_key.hpp>
#include <SushiRuntime/machine/device_facts.hpp>
#include <SushiRuntime/machine/device_kind.hpp>
#include <SushiRuntime/machine/part_executor.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>

#include <SushiRuntime/offload_coordination/device_pick.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

#include "support/registered_worker.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Names the first worker of a test. */
    constexpr PeerID K_FIRST{1};

    /** @brief Names the second worker of a test. */
    constexpr PeerID K_SECOND{2};

    /** @brief Names a worker no test registers. */
    constexpr PeerID K_STRANGER{9};

    /** @brief Returns the key of the device at @p ordinal of a worker's machine. */
    DeviceKey key_of(std::uint32_t ordinal)
    {
        DeviceKey key;
        key.ordinal = ordinal;
        return key;
    }

    /** @brief Returns the device at @p ordinal of a worker as a plan names it. */
    WorkerDevice device_of(PeerID peer, std::uint32_t ordinal)
    {
        return WorkerDevice{peer.value, key_of(ordinal)};
    }

    /** @brief Picks among workers whose list holds the devices 5 and 3, in this order. */
    class Small_DevicePick : public ::testing::Test
    {
        protected:
            /** @brief Registers a worker with @p max_jobs slots. */
            void add_worker(PeerID peer, std::uint32_t max_jobs)
            {
                Wire::WorkerRegistration registration;
                registration.facts.devices = {
                    DeviceFacts{DeviceKind::GPU, "Test GPU", 4096, key_of(5)},
                    DeviceFacts{DeviceKind::GPU, "Test GPU", 4096, key_of(3)}};
                registration.max_jobs = max_jobs;
                TestSupport::register_worker(directory_, peer, std::move(registration),
                                             std::chrono::steady_clock::time_point());
            }

            /// @brief The workers.
            WorkerDirectory directory_;
    };

    /** @brief Tests that the answer is the device's place in the worker's list, not its ordinal. */
    TEST_F(Small_DevicePick, AKeyIsAnsweredWithThePlaceOfItsDevice)
    {
        add_worker(K_FIRST, 4);

        EXPECT_EQ(pick_by_device(directory_, device_of(K_FIRST, 5)), std::optional<std::size_t>(0));
        EXPECT_EQ(pick_by_device(directory_, device_of(K_FIRST, 3)), std::optional<std::size_t>(1));
    }

    /** @brief Tests that each part takes one slot of its worker, as a task does. */
    TEST_F(Small_DevicePick, Regression_APartTakesOneOfItsWorkersSlots)
    {
        add_worker(K_FIRST, 1);
        ASSERT_TRUE(pick_by_device(directory_, device_of(K_FIRST, 5)).has_value());

        EXPECT_FALSE(pick_by_device(directory_, device_of(K_FIRST, 5)).has_value());

        directory_.free_slot(K_FIRST);
        EXPECT_TRUE(pick_by_device(directory_, device_of(K_FIRST, 5)).has_value());
    }

    /** @brief Tests that a part for a device its worker lacks takes no slot. */
    TEST_F(Small_DevicePick, APartForADeviceItsWorkerLacksTakesNoSlot)
    {
        add_worker(K_FIRST, 1);

        EXPECT_FALSE(pick_by_device(directory_, device_of(K_FIRST, 7)).has_value());

        EXPECT_TRUE(pick_by_device(directory_, device_of(K_FIRST, 5)).has_value())
            << "the one slot is still free";
    }

    /** @brief Tests that a worker refused parts gets none and the others still do. */
    TEST_F(Small_DevicePick, AWorkerRefusedPartsGetsNoFurtherPart)
    {
        add_worker(K_FIRST, 4);
        add_worker(K_SECOND, 4);

        directory_.refuse_parts(K_FIRST);

        EXPECT_FALSE(pick_by_device(directory_, device_of(K_FIRST, 5)).has_value());
        EXPECT_TRUE(pick_by_device(directory_, device_of(K_SECOND, 5)).has_value());
    }

    /** @brief Tests that a part of a worker that is gone or never was is not counted. */
    TEST_F(Small_DevicePick, APartOfAWorkerThatIsGoneIsNotPicked)
    {
        add_worker(K_FIRST, 4);
        ASSERT_TRUE(directory_.remove_peer(K_FIRST).registered);

        EXPECT_FALSE(pick_by_device(directory_, device_of(K_FIRST, 5)).has_value());
        EXPECT_FALSE(pick_by_device(directory_, device_of(K_STRANGER, 5)).has_value());
    }
} // namespace
