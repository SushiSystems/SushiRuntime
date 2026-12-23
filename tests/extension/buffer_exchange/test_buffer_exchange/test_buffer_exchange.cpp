/**************************************************************************/
/* test_buffer_exchange.cpp                                               */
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
 * @file test_buffer_exchange.cpp
 * @brief Tests BufferExchange: chunking, reassembly, refused chunks, aborted pulls and statistics.
 * @see tests/extension/buffer_exchange/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include "exchange_fixtures.hpp"
#include "support/made_up_handle.hpp"
#include "support/shared_buffer_rig.hpp"

namespace BufferExchangeTests
{
    namespace
    {
        /** @brief Holds the buffer sizes that sit on and around a chunk boundary. */
        const std::vector<std::size_t> K_BOUNDARY_SIZES = {
            0, 1, K_CHUNK_BYTES - 1, K_CHUNK_BYTES, K_CHUNK_BYTES + 1, 3 * K_CHUNK_BYTES + 7};

        /** @brief Returns how many chunk frames a buffer of the given size is served in. */
        std::size_t expected_frame_count(std::size_t size)
        {
            return size == 0 ? 1 : (size + K_CHUNK_BYTES - 1) / K_CHUNK_BYTES;
        }

        /** @brief Checks each frame is a pull-reply chunk of the buffer and joins their data. */
        void expect_pull_frames_and_join(const std::vector<SentFrame>& frames,
                                         const BufferHandle& pulled, Bytes& joined)
        {
            joined.clear();
            for (std::size_t index = 0; index < frames.size(); ++index)
            {
                const bool last = index + 1 == frames.size();
                ASSERT_EQ(frames[index].type, MessageType::BufferChunk);
                EXPECT_EQ(frames[index].flags, last ? Wire::K_FRAME_FLAG_LAST_CHUNK : 0);

                Wire::BufferChunkMessage chunk;
                ASSERT_TRUE(
                    Wire::BufferChunkMessage::decode(view_of(frames[index].payload), chunk).ok());
                EXPECT_EQ(chunk.purpose, Wire::ChunkPurpose::PullReply);
                EXPECT_EQ(chunk.task_id, 0u);
                EXPECT_EQ(chunk.handle.id, pulled.id);
                EXPECT_EQ(chunk.handle.version, pulled.version);
                EXPECT_EQ(chunk.handle.size_bytes, pulled.size_bytes);
                EXPECT_EQ(chunk.offset, joined.size());
                EXPECT_LE(chunk.data.size(), K_CHUNK_BYTES);
                EXPECT_EQ(frames[index].payload.size(),
                          Wire::BufferChunkMessage::K_PREFIX_BYTES + chunk.data.size());
                joined.insert(joined.end(), chunk.data.begin(), chunk.data.end());
            }
        }

        /** @brief Sends each pulled chunk back as a task-output chunk for another buffer. */
        void expect_frames_apply_as_output(BufferExchange& exchange,
                                           const std::vector<SentFrame>& frames,
                                           const BufferHandle& written)
        {
            for (std::size_t index = 0; index < frames.size(); ++index)
            {
                const bool last = index + 1 == frames.size();
                Wire::BufferChunkMessage chunk;
                ASSERT_TRUE(
                    Wire::BufferChunkMessage::decode(view_of(frames[index].payload), chunk).ok());
                chunk.purpose = Wire::ChunkPurpose::TaskOutput;
                chunk.task_id = K_TASK_ID;
                chunk.handle = written;
                EXPECT_EQ(exchange.apply_output_chunk(K_WORKER, chunk, last),
                          last ? ChunkStatus::Completed : ChunkStatus::Applied);
            }
        }

        /** @brief Checks only the final frame carries the last-chunk flag and ends the stream. */
        void expect_only_the_final_frame_is_last(const std::vector<SentFrame>& frames)
        {
            ASSERT_FALSE(frames.empty());
            for (std::size_t index = 0; index + 1 < frames.size(); ++index)
            {
                EXPECT_EQ(frames[index].status, FrameSourceStatus::Frame);
                EXPECT_EQ(frames[index].flags, 0);
            }
            EXPECT_EQ(frames.back().status, FrameSourceStatus::FinalFrame);
            EXPECT_EQ(frames.back().type, MessageType::BufferChunk);
            EXPECT_EQ(frames.back().flags, Wire::K_FRAME_FLAG_LAST_CHUNK);
        }
    } // namespace

    /** @brief Runs a test once per buffer size on and around a chunk boundary. */
    class Small_BufferExchangeBoundary : public ::testing::TestWithParam<std::size_t>
    {
    };

    TEST_P(Small_BufferExchangeBoundary, ChunkedRoundTrip)
    {
        const std::size_t size = GetParam();
        Bytes source = guarded_pattern(size, 7);
        Bytes destination(size + 1, K_GUARD);
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle pulled = rig.share(source.data(), size);
        const BufferHandle written = rig.share(destination.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({pulled}, {written})));

        const std::vector<SentFrame> frames = pull_all(exchange, pulled);
        ASSERT_EQ(frames.size(), expected_frame_count(size));
        Bytes reassembled;
        expect_pull_frames_and_join(frames, pulled, reassembled);
        expect_frames_apply_as_output(exchange, frames, written);

        reassembled.push_back(K_GUARD);
        EXPECT_EQ(reassembled, source);
        EXPECT_EQ(destination, source);
        EXPECT_EQ(exchange.finish_task(K_TASK_ID), TaskEnd::Whole);
        EXPECT_EQ(exchange.finish_task(K_TASK_ID), TaskEnd::Incomplete);
        const BufferExchangeStatistics statistics = exchange.statistics();
        EXPECT_EQ(statistics.chunks_sent, expected_frame_count(size));
        EXPECT_EQ(statistics.chunks_received, expected_frame_count(size));
        EXPECT_EQ(statistics.transfers_aborted, 0u);
        EXPECT_EQ(statistics.stale_writebacks, 0u);
    }

    TEST_P(Small_BufferExchangeBoundary, EveryStreamEndsWithALastChunk)
    {
        const std::size_t size = GetParam();
        Bytes source = guarded_pattern(size, 11);
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle handle = rig.share(source.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({handle}, {})));

        const std::vector<SentFrame> frames = pull_all(exchange, handle);

        expect_only_the_final_frame_is_last(frames);
    }

    TEST_P(Small_BufferExchangeBoundary, ACallAfterTheFinalFrameFinishesAndLeavesTheFrameAlone)
    {
        const std::size_t size = GetParam();
        Bytes source = guarded_pattern(size, 11);
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle handle = rig.share(source.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({handle}, {})));
        OutboundFrame frame;
        const std::unique_ptr<FrameSource> stream =
            exchange.serve_pull(K_WORKER, handle.id, handle.version);
        drain(*stream, frame);
        const Bytes final_payload = frame.payload;

        EXPECT_EQ(stream->next(frame), FrameSourceStatus::Finished);

        EXPECT_EQ(frame.payload, final_payload);
    }

    INSTANTIATE_TEST_SUITE_P(Rows, Small_BufferExchangeBoundary,
                             ::testing::ValuesIn(K_BOUNDARY_SIZES));

    TEST(Small_BufferExchangeTest, ATaskNamingABufferWithNoInstanceIsNotOpened)
    {
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        BufferHandle nowhere;
        nowhere.id = TestSupport::made_up_handle(999);
        nowhere.version = 1;

        EXPECT_FALSE(exchange.open_task(K_TASK_ID, whole_task({nowhere}, {})));
        EXPECT_FALSE(exchange.open_task(K_TASK_ID + 1, whole_task({}, {nowhere})));

        EXPECT_EQ(exchange.finish_task(K_TASK_ID), TaskEnd::Incomplete);
        EXPECT_EQ(exchange.finish_task(K_TASK_ID + 1), TaskEnd::Incomplete);
    }

    namespace
    {
        /** @brief Holds a chunk version that differs from the version the buffer is at. */
        struct ForgedVersionRow
        {
            const char* meaning; /**< How the chunk's version differs. */
            int added;           /**< Added to the buffer's version. */
        };

        /** @brief Names a row by its meaning in a test report. */
        std::string name_of_forged(const ::testing::TestParamInfo<ForgedVersionRow>& info)
        {
            return info.param.meaning;
        }

        const ForgedVersionRow K_FORGED_VERSIONS[] = {{"OneVersionAhead", 1},
                                                      {"OneVersionBehind", -1}};
    } // namespace

    /** @brief Runs a test once per way a chunk's version can disagree with its task's. */
    class Small_BufferExchangeForgedVersion : public ::testing::TestWithParam<ForgedVersionRow>
    {
    };

    TEST_P(Small_BufferExchangeForgedVersion, ChunkIsStaleAndWritesNothing)
    {
        const std::size_t size = 2 * K_CHUNK_BYTES;
        const Bytes untouched = guarded_pattern(size, 23);
        const Bytes payload = guarded_pattern(size, 59);
        Bytes destination = untouched;
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        BufferHandle forged = rig.share(destination.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({}, {forged})));
        forged.version = static_cast<std::uint32_t>(forged.version + GetParam().added);

        EXPECT_EQ(apply_piece(exchange, forged, payload, 0), ChunkStatus::Stale);

        EXPECT_EQ(destination, untouched);
        EXPECT_EQ(exchange.statistics().stale_writebacks, 1u);
    }

    INSTANTIATE_TEST_SUITE_P(Rows, Small_BufferExchangeForgedVersion,
                             ::testing::ValuesIn(K_FORGED_VERSIONS), name_of_forged);

    TEST(Small_BufferExchangeTest, Regression_AnOutputLandsThoughANeighbourRaisedTheVersion)
    {
        const std::size_t size = 2 * K_CHUNK_BYTES;
        const Bytes payload = guarded_pattern(size, 59);
        Bytes destination = guarded_pattern(size, 23);
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle dispatched = rig.share(destination.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({}, {dispatched})));
        ASSERT_EQ(apply_piece(exchange, dispatched, payload, 0), ChunkStatus::Applied);
        // A node that writes another window of the buffer ends and raises its one version.
        rig.bump_address(destination.data());

        EXPECT_EQ(apply_piece(exchange, dispatched, payload, 1), ChunkStatus::Completed);

        EXPECT_EQ(exchange.finish_task(K_TASK_ID), TaskEnd::Whole);
        EXPECT_EQ(destination, payload);
        EXPECT_EQ(exchange.statistics().stale_writebacks, 0u);
    }

    TEST(Small_BufferExchangeTest, AGapRefusesTheMissingPieceAndTheOneAfterIt)
    {
        const std::size_t size = 3 * K_CHUNK_BYTES + 7;
        const Bytes payload = guarded_pattern(size, 5);
        Bytes destination(size + 1, K_GUARD);
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle handle = rig.share(destination.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({}, {handle})));
        ASSERT_EQ(apply_piece(exchange, handle, payload, 0), ChunkStatus::Applied);

        EXPECT_EQ(apply_piece(exchange, handle, payload, 2), ChunkStatus::Gap);

        // Piece 1 was the next expected one; the gap discarded the transfer, so it is refused too.
        EXPECT_EQ(apply_piece(exchange, handle, payload, 1), ChunkStatus::Gap);
        EXPECT_EQ(exchange.finish_task(K_TASK_ID), TaskEnd::Incomplete);
    }

    TEST(Small_BufferExchangeTest, ATransferRestartsFromPieceZeroAfterAGap)
    {
        const std::size_t size = 3 * K_CHUNK_BYTES + 7;
        const Bytes payload = guarded_pattern(size, 5);
        Bytes destination(size + 1, K_GUARD);
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle handle = rig.share(destination.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({}, {handle})));
        ASSERT_EQ(apply_piece(exchange, handle, payload, 0), ChunkStatus::Applied);
        ASSERT_EQ(apply_piece(exchange, handle, payload, 2), ChunkStatus::Gap);

        EXPECT_EQ(apply_piece(exchange, handle, payload, 0), ChunkStatus::Applied);
        EXPECT_EQ(apply_piece(exchange, handle, payload, 1), ChunkStatus::Applied);
        EXPECT_EQ(apply_piece(exchange, handle, payload, 2), ChunkStatus::Applied);
        EXPECT_EQ(apply_piece(exchange, handle, payload, 3), ChunkStatus::Completed);

        EXPECT_EQ(exchange.finish_task(K_TASK_ID), TaskEnd::Whole);
        EXPECT_EQ(destination, payload);
    }

    TEST(Small_BufferExchangeTest, ADuplicateChunkDiscardsTheTransfer)
    {
        const std::size_t size = 3 * K_CHUNK_BYTES;
        const Bytes payload = guarded_pattern(size, 3);
        Bytes destination(size + 1, K_GUARD);
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle handle = rig.share(destination.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({}, {handle})));
        ASSERT_EQ(apply_piece(exchange, handle, payload, 0), ChunkStatus::Applied);
        ASSERT_EQ(apply_piece(exchange, handle, payload, 1), ChunkStatus::Applied);

        EXPECT_EQ(apply_piece(exchange, handle, payload, 1), ChunkStatus::Gap);

        EXPECT_EQ(apply_piece(exchange, handle, payload, 2), ChunkStatus::Gap);
        EXPECT_EQ(exchange.finish_task(K_TASK_ID), TaskEnd::Incomplete);
        EXPECT_EQ(exchange.statistics().chunks_received, 2u);
    }

    TEST(Small_BufferExchangeTest, AnOutputStartsOverAfterAChunkTheDeviceRefused)
    {
        const std::size_t size = 2 * K_CHUNK_BYTES;
        const Bytes payload = guarded_pattern(size, 3);
        Bytes destination(size + 1, K_GUARD);
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle handle = rig.share(destination.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({}, {handle})));
        ASSERT_EQ(apply_piece(exchange, handle, payload, 0), ChunkStatus::Applied);
        rig.memory().refuse_next_copy();
        ASSERT_EQ(apply_piece(exchange, handle, payload, 1), ChunkStatus::Failed);

        EXPECT_EQ(apply_piece(exchange, handle, payload, 1), ChunkStatus::Gap);
        EXPECT_EQ(apply_piece(exchange, handle, payload, 0), ChunkStatus::Applied);
        EXPECT_EQ(apply_piece(exchange, handle, payload, 1), ChunkStatus::Completed);

        EXPECT_EQ(exchange.finish_task(K_TASK_ID), TaskEnd::Whole);
        EXPECT_EQ(destination, payload);
    }

    TEST(Small_BufferExchangeTest, ReleasingABufferDuringAStreamAbortsItWithGone)
    {
        const std::size_t size = 3 * K_CHUNK_BYTES;
        std::unique_ptr<std::byte[]> storage = std::make_unique<std::byte[]>(size);
        std::fill(storage.get(), storage.get() + size, std::byte{0x5A});
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES, blocks_of(0));
        const BufferHandle handle = rig.share(storage.get(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({handle}, {})));
        OutboundFrame frame;
        const std::unique_ptr<FrameSource> stream =
            exchange.serve_pull(K_WORKER, handle.id, handle.version);
        ASSERT_EQ(stream->next(frame), FrameSourceStatus::Frame);
        ASSERT_EQ(frame.type, MessageType::BufferChunk);
        // The allocation is freed for real, so a read of it after this line fails under ASan.
        ASSERT_EQ(rig.unshare(storage.get()), handle.id);
        storage.reset();

        const std::vector<SentFrame> rest = drain(*stream, frame);

        ASSERT_EQ(rest.size(), 1u);
        expect_abort(rest.front(), handle, Wire::AbortReason::Gone);
        EXPECT_EQ(stream->next(frame), FrameSourceStatus::Finished);
        EXPECT_EQ(exchange.statistics().chunks_sent, 1u);
        EXPECT_EQ(exchange.statistics().transfers_aborted, 1u);
    }

    TEST(Small_BufferExchangeTest, ACopyTheDeviceRefusesDuringAStreamAbortsItWithGone)
    {
        const std::size_t size = 2 * K_CHUNK_BYTES;
        Bytes source = guarded_pattern(size, 13);
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle handle = rig.share(source.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({handle}, {})));
        rig.memory().refuse_next_copy();

        const std::vector<SentFrame> only = pull_all(exchange, handle);

        ASSERT_EQ(only.size(), 1u);
        expect_abort(only.front(), handle, Wire::AbortReason::Gone);
        EXPECT_EQ(exchange.statistics().chunks_sent, 0u);
    }

    TEST(Small_BufferExchangeTest, Regression_AStreamGoesOnThoughANeighbourRaisedTheVersion)
    {
        const std::size_t size = 3 * K_CHUNK_BYTES;
        Bytes source = guarded_pattern(size, 13);
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle handle = rig.share(source.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({handle}, {})));
        OutboundFrame frame;
        const std::unique_ptr<FrameSource> stream =
            exchange.serve_pull(K_WORKER, handle.id, handle.version);
        ASSERT_EQ(stream->next(frame), FrameSourceStatus::Frame);
        rig.bump_address(source.data());

        const Bytes rest = joined_data(drain(*stream, frame));

        ASSERT_EQ(rest.size(), 2 * K_CHUNK_BYTES);
        EXPECT_TRUE(std::equal(rest.begin(), rest.end(), source.begin() + K_CHUNK_BYTES));
        EXPECT_EQ(exchange.statistics().chunks_sent, 3u);
        EXPECT_EQ(exchange.statistics().transfers_aborted, 0u);
    }

    TEST(Small_BufferExchangeTest, Regression_APullOfAVersionTheBufferLeftIsServedToATaskInFlight)
    {
        const std::size_t size = 3 * K_CHUNK_BYTES;
        Bytes source = guarded_pattern(size, 13);
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle handle = rig.share(source.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({handle}, {})));
        rig.bump_address(source.data());

        Bytes pulled = joined_data(pull_all(exchange, handle));

        pulled.push_back(K_GUARD);
        EXPECT_EQ(pulled, source);
        EXPECT_EQ(exchange.statistics().transfers_aborted, 0u);
    }

    namespace
    {
        /** @brief Holds a pull that no task of the asking worker reads. */
        struct UnreadPullRow
        {
            const char* meaning;         /**< Why no task reads what is asked for. */
            bool asks_for_output;        /**< Whether the pull names the buffer the task writes. */
            std::uint32_t version_added; /**< Added to the version the task reads. */
            std::uint32_t worker_added;  /**< Added to the worker the task runs on. */
        };

        /** @brief Names a row by its meaning in a test report. */
        std::string name_of_unread(const ::testing::TestParamInfo<UnreadPullRow>& info)
        {
            return info.param.meaning;
        }

        const UnreadPullRow K_UNREAD_PULLS[] = {
            {"OfABufferTheTaskOnlyWrites", true, 0, 0},
            {"OfAVersionNoTaskReads", false, 1, 0},
            {"FromAWorkerThatRunsNoReader", false, 0, 1},
        };
    } // namespace

    /** @brief Runs a test once per way a pull can name what no task of its worker reads. */
    class Small_BufferExchangeUnreadPull : public ::testing::TestWithParam<UnreadPullRow>
    {
    };

    TEST_P(Small_BufferExchangeUnreadPull, IsRefusedWithGone)
    {
        Bytes input = guarded_pattern(K_CHUNK_BYTES, 3);
        Bytes output = guarded_pattern(K_CHUNK_BYTES, 5);
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle read = rig.share(input.data(), K_CHUNK_BYTES);
        const BufferHandle written = rig.share(output.data(), K_CHUNK_BYTES);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({read}, {written})));
        BufferHandle asked = GetParam().asks_for_output ? written : read;
        asked.version += GetParam().version_added;

        const std::vector<SentFrame> only =
            pull_all(exchange, asked, PeerID{K_WORKER.value + GetParam().worker_added});

        ASSERT_EQ(only.size(), 1u);
        expect_abort(only.front(), asked, Wire::AbortReason::Gone);
        EXPECT_EQ(exchange.statistics().transfers_aborted, 1u);
    }

    INSTANTIATE_TEST_SUITE_P(Rows, Small_BufferExchangeUnreadPull,
                             ::testing::ValuesIn(K_UNREAD_PULLS), name_of_unread);

    namespace
    {
        /** @brief Holds a chunk that is malformed in one way, and whether it is flagged last. */
        struct MalformedRow
        {
            const char* meaning; /**< What is wrong with the chunk. */
            Wire::BufferChunkMessage (*build)(const BufferHandle&, const Bytes&); /**< Builds it. */
            bool last;                                                            /**< Its flag. */
        };

        /** @brief Names a row by its meaning in a test report. */
        std::string name_of_malformed(const ::testing::TestParamInfo<MalformedRow>& info)
        {
            return info.param.meaning;
        }

        /** @brief Returns a first piece whose purpose is a pull reply. */
        Wire::BufferChunkMessage pull_reply_purpose(const BufferHandle& handle,
                                                    const Bytes& payload)
        {
            Wire::BufferChunkMessage chunk = output_chunk(handle, payload, 0);
            chunk.purpose = Wire::ChunkPurpose::PullReply;
            return chunk;
        }

        /** @brief Returns a first piece of a buffer the task does not write. */
        Wire::BufferChunkMessage another_buffer(const BufferHandle& handle, const Bytes& payload)
        {
            BufferHandle other = handle;
            other.id = TestSupport::made_up_handle(999);
            return output_chunk(other, payload, 0);
        }

        /** @brief Returns a first piece that declares one byte more than the buffer holds. */
        Wire::BufferChunkMessage larger_declared_size(const BufferHandle& handle,
                                                      const Bytes& payload)
        {
            BufferHandle larger = handle;
            larger.size_bytes = handle.size_bytes + 1;
            return output_chunk(larger, payload, 0);
        }

        /** @brief Returns a second piece shifted one byte past the buffer's end. */
        Wire::BufferChunkMessage runs_past_the_end(const BufferHandle& handle, const Bytes& payload)
        {
            Wire::BufferChunkMessage chunk = output_chunk(handle, payload, 1);
            chunk.offset += 1;
            return chunk;
        }

        /** @brief Returns the first piece unchanged. */
        Wire::BufferChunkMessage honest_first_piece(const BufferHandle& handle,
                                                    const Bytes& payload)
        {
            return output_chunk(handle, payload, 0);
        }

        const MalformedRow K_MALFORMED_CHUNKS[] = {
            {"PullReplyPurpose", pull_reply_purpose, false},
            {"ABufferTheTaskDoesNotWrite", another_buffer, false},
            {"DeclaredSizeOtherThanTheBuffers", larger_declared_size, false},
            {"RunningPastTheEnd", runs_past_the_end, false},
            {"FlaggedLastBeforeTheEnd", honest_first_piece, true},
        };
    } // namespace

    /** @brief Runs a test once per way a task-output chunk can be malformed. */
    class Small_BufferExchangeMalformedChunk : public ::testing::TestWithParam<MalformedRow>
    {
    };

    TEST_P(Small_BufferExchangeMalformedChunk, IsRefusedBeforeAnyWrite)
    {
        const std::size_t size = 2 * K_CHUNK_BYTES;
        const Bytes untouched = guarded_pattern(size, 17);
        const Bytes payload = guarded_pattern(size, 29);
        Bytes destination = untouched;
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle handle = rig.share(destination.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({}, {handle})));
        const Wire::BufferChunkMessage chunk = GetParam().build(handle, payload);

        EXPECT_EQ(exchange.apply_output_chunk(K_WORKER, chunk, GetParam().last),
                  ChunkStatus::Malformed);

        EXPECT_EQ(destination, untouched);
        EXPECT_EQ(exchange.statistics().chunks_received, 0u);
    }

    INSTANTIATE_TEST_SUITE_P(Rows, Small_BufferExchangeMalformedChunk,
                             ::testing::ValuesIn(K_MALFORMED_CHUNKS), name_of_malformed);

    TEST(Small_BufferExchangeTest, AChunkFromAnotherConnectionIsRefusedAndTheOutputGoesOn)
    {
        const std::size_t size = 2 * K_CHUNK_BYTES;
        const Bytes payload = guarded_pattern(size, 31);
        Bytes destination(size + 1, K_GUARD);
        TestSupport::SharedBufferRig rig;
        BufferExchange exchange(rig.buffers(), K_CHUNK_BYTES);
        const BufferHandle handle = rig.share(destination.data(), size);
        ASSERT_TRUE(exchange.open_task(K_TASK_ID, whole_task({}, {handle})));
        ASSERT_EQ(apply_piece(exchange, handle, payload, 0), ChunkStatus::Applied);
        const Wire::BufferChunkMessage foreign = output_chunk(handle, payload, 1);

        EXPECT_EQ(exchange.apply_output_chunk(PeerID{K_WORKER.value + 1}, foreign, true),
                  ChunkStatus::Unexpected);

        EXPECT_EQ(apply_piece(exchange, handle, payload, 1), ChunkStatus::Completed);
    }
} // namespace BufferExchangeTests
