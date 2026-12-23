/**************************************************************************/
/* test_task_end.cpp                                                      */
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
 * @file test_task_end.cpp
 * @brief Tests that the end of a task ends the copies BufferExchange makes for it.
 * @see tests/extension/buffer_exchange/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <functional>
#include <future>
#include <memory>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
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
        /** @brief Holds the size of the buffer the tests move: three chunks. */
        constexpr std::size_t K_SIZE = 3 * K_CHUNK_BYTES;

        /** @brief Holds a second task of the same worker. */
        constexpr std::uint64_t K_OTHER_TASK_ID = K_TASK_ID + 1;

        /** @brief Holds how long a copy in progress waits for the end that must not come first. */
        constexpr std::chrono::milliseconds K_GRACE{50};
    } // namespace

    /** @brief Holds a shared buffer and an exchange over it. */
    class Small_TaskEnd : public ::testing::Test
    {
        protected:
            Bytes buffer_ = guarded_pattern(K_SIZE, 3);
            const Bytes payload_ = guarded_pattern(K_SIZE, 8);
            TestSupport::SharedBufferRig rig_;
            BufferExchange exchange_{rig_.buffers(), K_CHUNK_BYTES, blocks_of(0)};
            BufferHandle handle_ = rig_.share(buffer_.data(), K_SIZE);
    };

    TEST_F(Small_TaskEnd, Regression_AChunkOfATaskThatWasTakenBackIsRefusedAndWritesNothing)
    {
        const Bytes untouched = buffer_;
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({}, {handle_})));

        exchange_.forget_task(K_TASK_ID);

        EXPECT_EQ(apply_piece(exchange_, handle_, payload_, 0), ChunkStatus::Unexpected);
        EXPECT_EQ(buffer_, untouched);
        EXPECT_EQ(exchange_.finish_task(K_TASK_ID), TaskEnd::Incomplete);
    }

    TEST_F(Small_TaskEnd, Regression_AStreamStopsWhenNoTaskReadsItsVersionAnyMore)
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

    TEST_F(Small_TaskEnd, AStreamGoesOnForAnotherTaskOfItsWorkerThatReadsTheVersion)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({handle_}, {})));
        ASSERT_TRUE(exchange_.open_task(K_OTHER_TASK_ID, whole_task({handle_}, {})));
        OutboundFrame frame;
        const std::unique_ptr<FrameSource> stream =
            exchange_.serve_pull(K_WORKER, handle_.id, handle_.version);
        ASSERT_EQ(stream->next(frame), FrameSourceStatus::Frame);

        exchange_.forget_task(K_TASK_ID);

        const std::vector<SentFrame> rest = drain(*stream, frame);
        ASSERT_EQ(rest.size(), 2u);
        const Bytes tail = joined_data(rest);
        EXPECT_EQ(tail, Bytes(buffer_.begin() + K_CHUNK_BYTES, buffer_.begin() + K_SIZE));
    }

    /** @brief Runs a copy on a second thread and checks the end of its task waits for it. */
    class Medium_TaskEnd : public Small_TaskEnd
    {
        protected:
            /** @brief Returns whether forget_task() returned while @p copy was still copying. */
            bool outlives_its_task(const std::function<void()>& copy)
            {
                std::promise<void> copying;
                std::promise<void> forgotten;
                std::future<void> is_forgotten = forgotten.get_future();
                bool outlived = false;
                rig_.memory().before_next_copy(
                    [&]()
                    {
                        copying.set_value();
                        outlived = is_forgotten.wait_for(K_GRACE) == std::future_status::ready;
                    });

                std::thread copier(copy);
                copying.get_future().wait();
                exchange_.forget_task(K_TASK_ID);
                forgotten.set_value();
                copier.join();
                return outlived;
            }
    };

    TEST_F(Medium_TaskEnd, Regression_TheEndOfATaskWaitsForTheOutputChunkBeingWritten)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({}, {handle_})));

        EXPECT_FALSE(outlives_its_task(
            [this]()
            {
                EXPECT_EQ(apply_piece(exchange_, handle_, payload_, 0), ChunkStatus::Applied);
            }));
    }

    TEST_F(Medium_TaskEnd, Regression_TheEndOfATaskWaitsForTheInputChunkBeingRead)
    {
        ASSERT_TRUE(exchange_.open_task(K_TASK_ID, whole_task({handle_}, {})));
        const std::unique_ptr<FrameSource> stream =
            exchange_.serve_pull(K_WORKER, handle_.id, handle_.version);

        EXPECT_FALSE(outlives_its_task(
            [&stream]()
            {
                OutboundFrame frame;
                EXPECT_EQ(stream->next(frame), FrameSourceStatus::Frame);
            }));
    }
} // namespace BufferExchangeTests
