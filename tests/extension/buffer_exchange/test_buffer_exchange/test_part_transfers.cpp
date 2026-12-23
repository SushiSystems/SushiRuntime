/**************************************************************************/
/* test_part_transfers.cpp                                                */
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
 * @file test_part_transfers.cpp
 * @brief Tests BufferExchange for parts of split nodes, which send back only the runs they write.
 * @see tests/extension/buffer_exchange/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <cstddef>
#include <cstdint>

#include <gtest/gtest.h>

#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include "exchange_fixtures.hpp"
#include "support/shared_buffer_rig.hpp"

namespace BufferExchangeTests
{
    namespace
    {
        /** @brief Holds the size of the output every part writes into. */
        constexpr std::size_t K_SIZE = 64;

        /** @brief Holds the byte the local parts left in the buffer. */
        constexpr std::byte K_LOCAL{0x11};

        /** @brief Holds the byte a worker sends. */
        constexpr std::byte K_REMOTE{0x77};

        /**
         * @brief Holds two runs of 8 bytes, 32 apart: rows 1 and 3 of 4 rows of 16 bytes, cut by
         *        rows.
         */
        constexpr ByteRuns K_TWO_RUNS{8, 8, 32, 2};

        /**
         * @brief Returns whether each byte of K_TWO_RUNS is K_REMOTE and every other one K_LOCAL.
         */
        bool holds_the_two_runs(const Bytes& buffer)
        {
            for (std::size_t index = 0; index < buffer.size(); ++index)
            {
                const bool is_remote = index % 32 >= 8 && index % 32 < 16;
                if (buffer[index] != (is_remote ? K_REMOTE : K_LOCAL))
                    return false;
            }
            return true;
        }

        /** @brief Returns whether every byte equals @p value. */
        bool is_all(const Bytes& buffer, std::byte value)
        {
            return std::all_of(buffer.begin(), buffer.end(),
                               [value](std::byte held) { return held == value; });
        }

        /**
         * @brief Returns the chunk of task @p task_id that carries bytes at an offset of a buffer.
         */
        Wire::BufferChunkMessage part_chunk(std::uint64_t task_id, const BufferHandle& handle,
                                            std::uint64_t offset, const Bytes& bytes)
        {
            Wire::BufferChunkMessage chunk = chunk_at(handle, offset, view_of(bytes));
            chunk.task_id = task_id;
            return chunk;
        }
    } // namespace

    /** @brief Holds a buffer of K_LOCAL bytes and an exchange over it. */
    class Small_PartTransfers : public ::testing::Test
    {
        protected:
            /** @brief Applies one chunk of a K_WORKER part. */
            ChunkStatus apply(std::uint64_t task_id, std::uint64_t offset, const Bytes& bytes,
                              bool last)
            {
                return exchange_.apply_output_chunk(
                    K_WORKER, part_chunk(task_id, handle_, offset, bytes), last);
            }

            Bytes buffer_ = Bytes(K_SIZE, K_LOCAL);
            TestSupport::SharedBufferRig rig_;
            BufferExchange exchange_{rig_.buffers(), K_CHUNK_BYTES};
            BufferHandle handle_ = rig_.share(buffer_.data(), K_SIZE);
    };

    TEST_F(Small_PartTransfers, ARemotePartsOutputLeavesTheLocalPartsBandsUntouched)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, part_task({}, handle_, K_TWO_RUNS)));
        const Bytes band(8, K_REMOTE);

        EXPECT_EQ(apply(K_TASK_ID, 8, band, false), ChunkStatus::Applied);
        EXPECT_EQ(apply(K_TASK_ID, 40, band, true), ChunkStatus::Completed);

        EXPECT_EQ(exchange_.finish_task(K_TASK_ID), TaskEnd::Whole);
        EXPECT_TRUE(holds_the_two_runs(buffer_));
    }

    TEST_F(Small_PartTransfers, TwoRemotePartsOnOneOutputBothLand)
    {
        constexpr std::uint64_t K_LOW = 5;
        constexpr std::uint64_t K_HIGH = 6;
        ASSERT_TRUE(exchange_.open_task(K_LOW, part_task({}, handle_, ByteRuns{0, 32, 32, 1})));
        ASSERT_TRUE(exchange_.open_task(K_HIGH, part_task({}, handle_, ByteRuns{32, 32, 32, 1})));
        const Bytes low(16, std::byte{0x21});
        const Bytes high(16, std::byte{0x42});

        // The two parts' chunks interleave, as two workers' streams do.
        EXPECT_EQ(apply(K_HIGH, 32, high, false), ChunkStatus::Applied);
        EXPECT_EQ(apply(K_LOW, 0, low, false), ChunkStatus::Applied);
        EXPECT_EQ(apply(K_HIGH, 48, high, true), ChunkStatus::Completed);
        EXPECT_EQ(apply(K_LOW, 16, low, true), ChunkStatus::Completed);

        EXPECT_EQ(exchange_.finish_task(K_LOW), TaskEnd::Whole);
        EXPECT_EQ(exchange_.finish_task(K_HIGH), TaskEnd::Whole);
        EXPECT_TRUE(is_all(Bytes(buffer_.begin(), buffer_.begin() + 32), std::byte{0x21}));
        EXPECT_TRUE(is_all(Bytes(buffer_.begin() + 32, buffer_.end()), std::byte{0x42}));
    }

    TEST_F(Small_PartTransfers, AChunkOutsideTheRunsIsRefusedAndWritesNothing)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, part_task({}, handle_, K_TWO_RUNS)));
        const Bytes across(16, K_REMOTE);

        // Starts in the first run and goes past its end, into a local part's band.
        EXPECT_EQ(apply(K_TASK_ID, 8, across, false), ChunkStatus::Malformed);

        EXPECT_TRUE(is_all(buffer_, K_LOCAL));
        EXPECT_EQ(exchange_.finish_task(K_TASK_ID), TaskEnd::Incomplete);
        EXPECT_EQ(exchange_.statistics().chunks_received, 0u);
    }

    TEST_F(Small_PartTransfers, AChunkInsideTheRunsButOutOfOrderIsAGap)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, part_task({}, handle_, K_TWO_RUNS)));
        const Bytes band(8, K_REMOTE);

        EXPECT_EQ(apply(K_TASK_ID, 40, band, true), ChunkStatus::Gap);

        EXPECT_TRUE(is_all(buffer_, K_LOCAL));
        EXPECT_EQ(exchange_.finish_task(K_TASK_ID), TaskEnd::Incomplete);
    }

    TEST_F(Small_PartTransfers, APartWithARunMissingIsNotWhole)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, part_task({}, handle_, K_TWO_RUNS)));
        const Bytes band(8, K_REMOTE);
        ASSERT_EQ(apply(K_TASK_ID, 8, band, false), ChunkStatus::Applied);

        EXPECT_EQ(exchange_.finish_task(K_TASK_ID), TaskEnd::Incomplete);
    }

    TEST_F(Small_PartTransfers, APartThatWritesNothingIsWholeAtOnce)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, part_task({}, handle_, ByteRuns{})));

        EXPECT_EQ(exchange_.finish_task(K_TASK_ID), TaskEnd::Whole);

        EXPECT_TRUE(is_all(buffer_, K_LOCAL));
    }

    TEST_F(Small_PartTransfers, Regression_APartWhoseBytesTheDeviceRefusedIsNotWhole)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, part_task({}, handle_, K_TWO_RUNS)));
        const Bytes band(8, K_REMOTE);
        ASSERT_EQ(apply(K_TASK_ID, 8, band, false), ChunkStatus::Applied);
        rig_.memory().refuse_next_copy();

        EXPECT_EQ(apply(K_TASK_ID, 40, band, true), ChunkStatus::Failed);

        EXPECT_EQ(exchange_.finish_task(K_TASK_ID), TaskEnd::Incomplete);
        EXPECT_EQ(exchange_.statistics().chunks_received, 1u);
    }
} // namespace BufferExchangeTests
