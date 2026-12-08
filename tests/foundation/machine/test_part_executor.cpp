/**************************************************************************/
/* test_part_executor.cpp                                                 */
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
 * @file test_part_executor.cpp
 * @brief Tests PartPlace, the place one part of a split node runs: this machine or a worker's device.
 * @see tests/foundation/machine/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/machine/part_executor.hpp>

using namespace SushiRuntime;

/** @brief Tests that a worker's device with the same number as a local queue never equals that queue. */
TEST(Small_PartExecutor, AWorkerDeviceIsNeverALocalQueueOfTheSameNumber)
{
    const PartExecutor local(LocalQueue{1});
    const PartExecutor remote(WorkerDevice{1, DeviceKey{}});

    EXPECT_NE(local, remote);
    ASSERT_NE(local.local(), nullptr);
    EXPECT_EQ(local.worker(), nullptr);
    EXPECT_EQ(local.local()->index, 1U);
    ASSERT_NE(remote.worker(), nullptr);
    EXPECT_EQ(remote.local(), nullptr);
    EXPECT_EQ(remote.worker()->worker, 1U);
}

/** @brief Tests that two workers' devices with the same key are different executors. */
TEST(Small_PartExecutor, TheSameDeviceKeyOnTwoWorkersNamesTwoExecutors)
{
    const PlannedExecutor first(WorkerDevice{1, DeviceKey{}});
    const PlannedExecutor second(WorkerDevice{2, DeviceKey{}});

    EXPECT_NE(first, second);
    EXPECT_EQ(first, PlannedExecutor(WorkerDevice{1, DeviceKey{}}));
    EXPECT_NE(PlannedExecutor(LocalDevice{DeviceKey{}}), first);
}
