/**************************************************************************/
/* test_task_instances.cpp                                                */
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
 * @file test_task_instances.cpp
 * @brief Tests which device's instance of a buffer BufferExchange reads and writes for a task.
 * @see tests/extension/buffer_exchange/README.md
 * @author Mustafa Garip
 */

#include <cstddef>

#include <gtest/gtest.h>

#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/buffer_exchange/task_transfers.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>

#include "exchange_fixtures.hpp"
#include "support/shared_buffer_rig.hpp"

namespace BufferExchangeTests
{
    /**
     * @brief Holds a buffer made on device 0 with a second instance on device 1, each with bytes of
     *        its own, so a test sees which one a copy used.
     */
    class Small_TaskInstances : public ::testing::Test
    {
        protected:
            /** @brief Returns the transfers of a task that stands in for a node on @p device. */
            static TaskTransfers on_device(std::size_t device, TaskTransfers transfers)
            {
                transfers.device = device;
                return transfers;
            }

            const Bytes at_home_ = Bytes(K_CHUNK_BYTES, std::byte{0x10});
            const Bytes on_second_ = Bytes(K_CHUNK_BYTES, std::byte{0x21});
            const Bytes sent_ = Bytes(K_CHUNK_BYTES, std::byte{0x77});
            TestSupport::SharedBufferRig rig_;
            BufferExchange exchange_{rig_.buffers(), K_CHUNK_BYTES};
            void* home_ = device_memory(rig_, 0, at_home_);
            void* second_ = device_memory(rig_, 1, on_second_);
            GlobalHandle id_ = rig_.table().place_made_on(home_, K_CHUNK_BYTES, 0);
    };

    TEST_F(Small_TaskInstances, Regression_APullReadsTheInstanceOfTheTasksOwnDevice)
    {
        rig_.table().add_instance(id_, second_, 1);
        const BufferHandle handle = rig_.buffers().share(id_, K_CHUNK_BYTES);
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, on_device(1, whole_task({handle}, {}))));

        EXPECT_EQ(joined_data(pull_all(exchange_, handle)), on_second_);
    }

    TEST_F(Small_TaskInstances, Regression_AnOutputLandsInTheInstanceOfTheTasksOwnDevice)
    {
        rig_.table().add_instance(id_, second_, 1);
        const BufferHandle handle = rig_.buffers().share(id_, K_CHUNK_BYTES);
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, on_device(1, whole_task({}, {handle}))));

        ASSERT_EQ(apply_piece(exchange_, handle, sent_, 0), ChunkStatus::Completed);

        EXPECT_EQ(rig_.memory().bytes_at(second_), sent_);
        EXPECT_EQ(rig_.memory().bytes_at(home_), at_home_);
    }

    TEST_F(Small_TaskInstances, ABufferWithNoInstanceThereIsReadAtItsHome)
    {
        const BufferHandle handle = rig_.buffers().share(id_, K_CHUNK_BYTES);
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, on_device(1, whole_task({handle}, {}))));

        EXPECT_EQ(joined_data(pull_all(exchange_, handle)), at_home_);
    }
} // namespace BufferExchangeTests
