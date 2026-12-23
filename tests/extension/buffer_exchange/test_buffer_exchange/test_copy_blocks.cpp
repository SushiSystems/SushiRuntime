/**************************************************************************/
/* test_copy_blocks.cpp                                                   */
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
 * @file test_copy_blocks.cpp
 * @brief Tests that BufferExchange joins chunks into one device copy and what that changes.
 * @see tests/extension/buffer_exchange/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/buffer_exchange/copy_block_limits.hpp>
#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include "exchange_fixtures.hpp"
#include "support/shared_buffer_rig.hpp"

namespace BufferExchangeTests
{
    namespace
    {
        /** @brief Holds the size of the buffer the tests move: five chunks. */
        constexpr std::size_t K_SIZE = 5 * K_CHUNK_BYTES;

        /** @brief Holds a second task of the same worker. */
        constexpr std::uint64_t K_OTHER_TASK_ID = K_TASK_ID + 1;
    } // namespace

    /** @brief Holds a buffer of five chunks and an exchange whose blocks hold two of them. */
    class Small_CopyBlocks : public ::testing::Test
    {
        protected:
            /** @brief Applies all five pieces of a payload and expects each to be taken. */
            static void expect_whole(BufferExchange& exchange, const BufferHandle& handle,
                                     const Bytes& payload)
            {
                for (std::size_t index = 0; index < 4; ++index)
                    EXPECT_EQ(apply_piece(exchange, handle, payload, index), ChunkStatus::Applied);
                EXPECT_EQ(apply_piece(exchange, handle, payload, 4), ChunkStatus::Completed);
            }

            /** @brief Returns limits that let one transfer at a time have a block of two chunks. */
            static CopyBlockLimits one_block()
            {
                return CopyBlockLimits{2 * K_CHUNK_BYTES, 2 * K_CHUNK_BYTES};
            }

            const Bytes before_ = guarded_pattern(K_SIZE, 3);
            const Bytes payload_ = guarded_pattern(K_SIZE, 8);
            Bytes buffer_ = before_;
            TestSupport::SharedBufferRig rig_;
            BufferExchange exchange_{rig_.buffers(), K_CHUNK_BYTES, blocks_of(2)};
            BufferHandle handle_ = rig_.share(buffer_.data(), K_SIZE);
    };

    TEST_F(Small_CopyBlocks, APullMakesOneCopyForEachBlock)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({handle_}, {})));

        Bytes pulled = joined_data(pull_all(exchange_, handle_));

        pulled.push_back(K_GUARD);
        EXPECT_EQ(pulled, buffer_);
        EXPECT_EQ(rig_.memory().copies(), 3u);
        EXPECT_EQ(exchange_.statistics().chunks_sent, 5u);
    }

    TEST_F(Small_CopyBlocks, AnOutputMakesOneCopyForEachBlock)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({}, {handle_})));

        expect_whole(exchange_, handle_, payload_);

        EXPECT_EQ(buffer_, payload_);
        EXPECT_EQ(rig_.memory().copies(), 3u);
        EXPECT_EQ(exchange_.finish_task(K_TASK_ID), TaskEnd::Whole);
    }

    TEST_F(Small_CopyBlocks, ABlockThatIsNoMultipleOfAChunkMovesTheSameBytes)
    {
        BufferExchange uneven(rig_.buffers(), K_CHUNK_BYTES,
                              CopyBlockLimits{K_CHUNK_BYTES * 5 / 2, K_SIZE * 2});
        Bytes copy(K_SIZE + 1, K_GUARD);
        const BufferHandle written = rig_.share(copy.data(), K_SIZE);
        ASSERT_TRUE(uneven.open_task(K_TASK_ID, whole_task({handle_}, {written})));

        const Bytes pulled = joined_data(pull_all(uneven, handle_));
        ASSERT_EQ(pulled.size(), K_SIZE);
        expect_whole(uneven, written, pulled);

        EXPECT_EQ(copy, buffer_);
    }

    TEST_F(Small_CopyBlocks, WithNoMemoryForABlockEachChunkIsCopiedAlone)
    {
        BufferExchange tight(rig_.buffers(), K_CHUNK_BYTES, one_block());
        ASSERT_TRUE(tight.open_task(K_TASK_ID, whole_task({handle_}, {})));
        OutboundFrame frame;
        const std::unique_ptr<FrameSource> holder =
            tight.serve_pull(K_WORKER, handle_.id, handle_.version);
        ASSERT_EQ(holder->next(frame), FrameSourceStatus::Frame);
        const std::size_t before = rig_.memory().copies();

        Bytes pulled = joined_data(pull_all(tight, handle_));

        pulled.push_back(K_GUARD);
        EXPECT_EQ(pulled, buffer_);
        EXPECT_EQ(rig_.memory().copies() - before, 5u);
    }

    TEST_F(Small_CopyBlocks, AStreamThatEndsGivesItsBlockBack)
    {
        BufferExchange tight(rig_.buffers(), K_CHUNK_BYTES, one_block());
        ASSERT_TRUE(tight.open_task(K_TASK_ID, whole_task({handle_}, {})));
        ASSERT_EQ(joined_data(pull_all(tight, handle_)).size(), K_SIZE);
        const std::size_t before = rig_.memory().copies();

        ASSERT_EQ(joined_data(pull_all(tight, handle_)).size(), K_SIZE);

        EXPECT_EQ(rig_.memory().copies() - before, 3u);
    }

    TEST_F(Small_CopyBlocks, ATaskTakenBackGivesTheBlockOfItsOutputBack)
    {
        BufferExchange tight(rig_.buffers(), K_CHUNK_BYTES, one_block());
        ASSERT_TRUE(tight.open_task(K_OTHER_TASK_ID, whole_task({handle_}, {})));
        ASSERT_TRUE(tight.open_task(K_TASK_ID, whole_task({}, {handle_})));
        ASSERT_EQ(apply_piece(tight, handle_, payload_, 0), ChunkStatus::Applied);
        tight.forget_task(K_TASK_ID);
        const std::size_t before = rig_.memory().copies();

        ASSERT_EQ(joined_data(pull_all(tight, handle_)).size(), K_SIZE);

        EXPECT_EQ(rig_.memory().copies() - before, 3u);
    }

    TEST_F(Small_CopyBlocks, AStreamWhoseTaskEndedSendsNothingMoreOfItsBlock)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({handle_}, {})));
        OutboundFrame frame;
        const std::unique_ptr<FrameSource> stream =
            exchange_.serve_pull(K_WORKER, handle_.id, handle_.version);
        ASSERT_EQ(stream->next(frame), FrameSourceStatus::Frame);

        exchange_.forget_task(K_TASK_ID);

        const std::vector<SentFrame> rest = drain(*stream, frame);
        ASSERT_EQ(rest.size(), 1u);
        expect_abort(rest.front(), handle_, Wire::AbortReason::Gone);
    }

    TEST_F(Small_CopyBlocks, ABlockTheDeviceRefusesStartsTheOutputOver)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({}, {handle_})));
        ASSERT_EQ(apply_piece(exchange_, handle_, payload_, 0), ChunkStatus::Applied);
        ASSERT_EQ(apply_piece(exchange_, handle_, payload_, 1), ChunkStatus::Applied);
        rig_.memory().refuse_next_copy();

        // Piece 2 finds the block full, and writing it is what the device refuses.
        EXPECT_EQ(apply_piece(exchange_, handle_, payload_, 2), ChunkStatus::Failed);

        EXPECT_EQ(apply_piece(exchange_, handle_, payload_, 3), ChunkStatus::Gap);
        expect_whole(exchange_, handle_, payload_);
        EXPECT_EQ(buffer_, payload_);
    }

    TEST_F(Small_CopyBlocks, ATransferThatStartsAgainDropsTheBytesOfItsBlock)
    {
        const Bytes other = guarded_pattern(K_SIZE, 91);
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({}, {handle_})));
        ASSERT_EQ(apply_piece(exchange_, handle_, other, 0), ChunkStatus::Applied);

        expect_whole(exchange_, handle_, payload_);

        EXPECT_EQ(buffer_, payload_);
        EXPECT_EQ(rig_.memory().copies(), 3u);
    }

    TEST_F(Small_CopyBlocks, EachRunOfAPartIsCopiedAlone)
    {
        // Two runs of two chunks with the third chunk of the buffer between them.
        const ByteRuns runs{0, 2 * K_CHUNK_BYTES, 3 * K_CHUNK_BYTES, 2};
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, part_task({}, handle_, runs)));

        for (const std::size_t index : {0, 1, 3})
            ASSERT_EQ(apply_piece(exchange_, handle_, payload_, index), ChunkStatus::Applied);
        ASSERT_EQ(apply_piece(exchange_, handle_, payload_, 4), ChunkStatus::Completed);

        Bytes expected = payload_;
        std::copy(before_.begin() + 2 * K_CHUNK_BYTES, before_.begin() + 3 * K_CHUNK_BYTES,
                  expected.begin() + 2 * K_CHUNK_BYTES);
        EXPECT_EQ(buffer_, expected);
        EXPECT_EQ(rig_.memory().copies(), 2u);
    }
} // namespace BufferExchangeTests
