/**************************************************************************/
/* test_rebuild_order.cpp                                                 */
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
 * @file test_rebuild_order.cpp
 * @brief Tests order_for_rebuild(): the producers of lost data run before the other tasks.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>

#include <SushiRuntime/offload_coordination/producer_table.hpp>
#include <SushiRuntime/offload_coordination/rebuild_order.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Returns a pending task with only its id set. */
    PendingTask task_with_id(std::uint64_t task_id)
    {
        PendingTask task;
        task.task_id = task_id;
        return task;
    }

    /** @brief Returns a lost instance of slot @p slot whose producer is task @p task_id. */
    LostInstance lost_from(std::uint32_t slot, std::uint64_t task_id)
    {
        LostInstance instance;
        instance.handle = GlobalHandle(1, 0, HandleKind::Buffer, HandleFlags::None, 1, slot);
        instance.producer.task_id = task_id;
        return instance;
    }
} // namespace

/** @brief Tests that producers of lost instances lead in handle order; the rest keep theirs. */
TEST(Small_RebuildOrder, ProducersOfLostInstancesRunFirstInHandleOrder)
{
    std::vector<PendingTask> tasks{task_with_id(1), task_with_id(2), task_with_id(3),
                                   task_with_id(4)};
    const std::vector<LostInstance> lost{lost_from(1, 3), lost_from(2, 4), lost_from(3, 3),
                                         lost_from(4, 9)};

    const std::size_t missing =
        order_for_rebuild(span<const LostInstance>(lost.data(), lost.size()), tasks);

    EXPECT_EQ(missing, 1u) << "task 9 is not among the worker's tasks";
    ASSERT_EQ(tasks.size(), 4u);
    EXPECT_EQ(tasks[0].task_id, 3u);
    EXPECT_EQ(tasks[1].task_id, 4u);
    EXPECT_EQ(tasks[2].task_id, 1u);
    EXPECT_EQ(tasks[3].task_id, 2u);
}
