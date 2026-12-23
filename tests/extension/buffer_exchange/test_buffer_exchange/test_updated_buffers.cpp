/**************************************************************************/
/* test_updated_buffers.cpp                                               */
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
 * @file test_updated_buffers.cpp
 * @brief Tests BufferExchange for a buffer a task both reads and writes.
 * @see tests/extension/buffer_exchange/README.md
 * @author Mustafa Garip
 */

#include <cstddef>

#include <gtest/gtest.h>

#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>

#include "exchange_fixtures.hpp"
#include "support/shared_buffer_rig.hpp"

namespace BufferExchangeTests
{
    namespace
    {
        /** @brief Holds the size of the buffer a task updates: two chunks. */
        constexpr std::size_t K_SIZE = 2 * K_CHUNK_BYTES;
    } // namespace

    /** @brief Holds a buffer as a dispatch leaves it: read at one version, written at the next. */
    class Small_UpdatedBuffers : public ::testing::Test
    {
        protected:
            void SetUp() override
            {
                read_ = rig_.share(buffer_.data(), K_SIZE);
                written_ = read_;
                rig_.buffers().bump({&written_, 1});
            }

            const Bytes before_ = guarded_pattern(K_SIZE, 3);
            const Bytes after_ = guarded_pattern(K_SIZE, 8);
            Bytes buffer_ = before_;
            TestSupport::SharedBufferRig rig_;
            BufferExchange exchange_{rig_.buffers(), K_CHUNK_BYTES};
            BufferHandle read_;
            BufferHandle written_;
    };

    TEST_F(Small_UpdatedBuffers, Regression_TheVersionTheTaskReadsIsServedAfterTheDispatchRaisedIt)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({read_}, {written_})));

        Bytes pulled = joined_data(pull_all(exchange_, read_));

        pulled.push_back(K_GUARD);
        EXPECT_EQ(pulled, before_);
        EXPECT_EQ(exchange_.statistics().transfers_aborted, 0u);
    }

    TEST_F(Small_UpdatedBuffers, TheBufferKeepsItsBytesUntilTheTaskFinishes)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({read_}, {written_})));

        ASSERT_EQ(apply_piece(exchange_, written_, after_, 0), ChunkStatus::Applied);
        ASSERT_EQ(apply_piece(exchange_, written_, after_, 1), ChunkStatus::Completed);
        EXPECT_EQ(buffer_, before_);

        EXPECT_EQ(exchange_.finish_task(K_TASK_ID), TaskEnd::Whole);
        EXPECT_EQ(buffer_, after_);
    }

    TEST_F(Small_UpdatedBuffers, Regression_AnUpdateIsWrittenThoughANeighbourRaisedTheVersion)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({read_}, {written_})));
        ASSERT_EQ(apply_piece(exchange_, written_, after_, 0), ChunkStatus::Applied);
        ASSERT_EQ(apply_piece(exchange_, written_, after_, 1), ChunkStatus::Completed);
        rig_.bump_address(buffer_.data());

        EXPECT_EQ(exchange_.finish_task(K_TASK_ID), TaskEnd::Whole);

        EXPECT_EQ(buffer_, after_);
    }

    TEST_F(Small_UpdatedBuffers, Regression_ATaskTakenBackLeavesTheBytesItsNextRunReads)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({read_}, {written_})));
        ASSERT_EQ(apply_piece(exchange_, written_, after_, 0), ChunkStatus::Applied);

        exchange_.forget_task(K_TASK_ID);

        EXPECT_EQ(buffer_, before_);
    }

    TEST_F(Small_UpdatedBuffers, Regression_ATaskWhoseOutputIsNotWholeLeavesTheBytesItsNextRunReads)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({read_}, {written_})));
        ASSERT_EQ(apply_piece(exchange_, written_, after_, 0), ChunkStatus::Applied);

        EXPECT_EQ(exchange_.finish_task(K_TASK_ID), TaskEnd::Incomplete);

        EXPECT_EQ(buffer_, before_);
    }

    TEST_F(Small_UpdatedBuffers, Regression_AnUpdateTheDeviceRefusesAtTheEndIsTorn)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({read_}, {written_})));
        ASSERT_EQ(apply_piece(exchange_, written_, after_, 0), ChunkStatus::Applied);
        ASSERT_EQ(apply_piece(exchange_, written_, after_, 1), ChunkStatus::Completed);
        rig_.memory().refuse_next_copy();

        EXPECT_EQ(exchange_.finish_task(K_TASK_ID), TaskEnd::Torn);

        EXPECT_EQ(buffer_, before_);
    }

    TEST_F(Small_UpdatedBuffers, APartWritesItsRunsAndNothingBetweenThem)
    {
        // Two runs of 8 bytes, 32 apart; a part reads and writes its buffer at one version.
        const ByteRuns runs{8, 8, 32, 2};
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, part_task({written_}, written_, runs)));
        const Bytes band(8, std::byte{0x77});
        ASSERT_EQ(
            exchange_.apply_output_chunk(K_WORKER, chunk_at(written_, 8, view_of(band)), false),
            ChunkStatus::Applied);
        ASSERT_EQ(
            exchange_.apply_output_chunk(K_WORKER, chunk_at(written_, 40, view_of(band)), true),
            ChunkStatus::Completed);
        EXPECT_EQ(buffer_, before_);

        EXPECT_EQ(exchange_.finish_task(K_TASK_ID), TaskEnd::Whole);

        Bytes expected = before_;
        for (const std::size_t start : {std::size_t{8}, std::size_t{40}})
            for (std::size_t index = start; index < start + 8; ++index)
                expected[index] = std::byte{0x77};
        EXPECT_EQ(buffer_, expected);
    }
} // namespace BufferExchangeTests
