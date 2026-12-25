/**************************************************************************/
/* test_join_device.cpp                                                   */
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
 * @file test_join_device.cpp
 * @brief Tests join_device_of(), the device a split node folds and lands on.
 * @see tests/engine/task/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <memory>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/machine/part_executor.hpp>
#include <SushiRuntime/task/join_device.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/placed_split.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Graph;

namespace
{
    /** @brief Returns a node whose parts sit on @p executors, in order. */
    sushi_ptr<Node> node_on(const std::vector<PartExecutor>& executors)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        auto placed = std::make_shared<PlacedSplit>();
        for (std::size_t index = 0; index < executors.size(); ++index)
            placed->parts.push_back({executors[index], SplitPart{0, index, index + 1, index, executors.size()}});
        node->placed_split = placed;
        return node;
    }

    TEST(Small_JoinDevice, AllPartsOnWorkersHaveNoJoinDeviceWithoutAStatedPlacement)
    {
        const sushi_ptr<Node> node =
            node_on({PartExecutor(WorkerDevice{1, DeviceKey{}}), PartExecutor(WorkerDevice{2, DeviceKey{}})});

        EXPECT_EQ(join_device_of(*node), std::nullopt);
    }

    TEST(Small_JoinDevice, AMixedNodeJoinsOnItsFirstLocalPart)
    {
        const sushi_ptr<Node> node = node_on({PartExecutor(WorkerDevice{1, DeviceKey{}}), PartExecutor(LocalQueue{1})});

        EXPECT_EQ(join_device_of(*node), std::optional<std::size_t>(1));
    }
} // namespace
