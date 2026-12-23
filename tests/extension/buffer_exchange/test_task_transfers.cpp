/**************************************************************************/
/* test_task_transfers.cpp                                                */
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
 * @file test_task_transfers.cpp
 * @brief Tests whole_buffer(), the runs of an output a task writes whole.
 * @see tests/extension/buffer_exchange/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/buffer_exchange/task_transfers.hpp>
#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    TEST(Small_TaskTransfers, AWholeBufferIsOneRunOfItsBytes)
    {
        BufferHandle handle;
        handle.size_bytes = 48;

        const ByteRuns runs = whole_buffer(handle);

        EXPECT_EQ(runs.start, 0u);
        EXPECT_EQ(runs.run_length, 48u);
        EXPECT_EQ(runs.run_count, 1u);
    }

    TEST(Small_TaskTransfers, AnEmptyBufferIsOneRunOfNoBytes)
    {
        const ByteRuns runs = whole_buffer(BufferHandle{});

        EXPECT_EQ(runs.run_length, 0u);
        EXPECT_EQ(runs.run_count, 1u);
    }
} // namespace
