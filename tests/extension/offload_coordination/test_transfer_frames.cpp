/**************************************************************************/
/* test_transfer_frames.cpp                                               */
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
 * @file test_transfer_frames.cpp
 * @brief Tests TransferFrames: which bytes a worker gets, and which of its bytes land.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/buffer_exchange/task_end.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/recording_transport_events.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/offload_coordination/peer_departure.hpp>
#include <SushiRuntime/offload_coordination/transfer_frames.hpp>

#include "offload_rig.hpp"
#include "support/worker_wire.hpp"

namespace OffloadTests
{
    /** @brief Exchanges the bytes of one task that reads first_ and writes second_. */
    class Small_TransferFrames : public OffloadRig
    {
        protected:
            /** @brief Fills the two buffers and sends the task. */
            void SetUp() override
            {
                OffloadRig::SetUp();
                returned_.bind(sink_);
                first_.fill(1.0f);
                second_.fill(2.0f);
                node_ = fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
                mark({node_});
                ASSERT_TRUE(dispatcher_.try_offload(*node_));
                dispatch_ = dispatch_at(0);
            }

            /** @brief Returns the chunk that carries the whole output of the task. */
            Wire::BufferChunkMessage output_chunk() const
            {
                Wire::BufferChunkMessage chunk;
                chunk.purpose = Wire::ChunkPurpose::TaskOutput;
                chunk.task_id = dispatch_.task_id;
                chunk.handle = dispatch_.outputs.at(0);
                chunk.data = span<const std::byte>(worker_bytes_.data(), worker_bytes_.size());
                return chunk;
            }

            /** @brief Returns the BUFFER_ABORT of the task's output at @p version. */
            Wire::BufferAbortMessage abort_at(std::uint32_t version) const
            {
                Wire::BufferAbortMessage abort;
                abort.id = dispatch_.outputs.at(0).id;
                abort.version = version;
                abort.task_id = dispatch_.task_id;
                return abort;
            }

            /// @brief The bytes the worker computed for second_.
            std::vector<std::byte> worker_bytes_ =
                TestSupport::WorkerWire::counting_bytes(sizeof(Storage), 1);

            /// @brief The node whose task is out.
            sushi_ptr<Node> node_;

            /// @brief The dispatch the worker received.
            Wire::TaskDispatchMessage dispatch_;

            /// @brief Closes a worker that breaks the protocol.
            PeerDeparture departure_{directory_, pending_, producers_, *master_, returned_};

            /// @brief The unit under test.
            TransferFrames frames_{pending_, directory_, exchange_, *master_, departure_, *clock_};
    };

    /** @brief Tests that a pull is answered with the bytes of the version it names. */
    TEST_F(Small_TransferFrames, APullIsAnsweredWithTheBytesOfItsVersion)
    {
        Wire::BufferRequestMessage request;
        request.id = dispatch_.inputs.at(0).id;
        request.version = dispatch_.inputs.at(0).version;

        frames_.serve(worker_peer_, request);
        executor_->run_all();

        const std::vector<RecordedFrame> chunks =
            worker_events_.frames_of(MessageType::BufferChunk);
        ASSERT_EQ(chunks.size(), 1u);
        const Wire::BufferChunkMessage chunk =
            TestSupport::WorkerWire::decode<Wire::BufferChunkMessage>(chunks[0]);
        EXPECT_EQ(chunk.handle.version, request.version);
        EXPECT_EQ(std::vector<std::byte>(chunk.data.begin(), chunk.data.end()), bytes_of(first_));
    }

    /** @brief Tests that the output of the task that is out lands in its buffer. */
    TEST_F(Small_TransferFrames, AnOutputOfAPendingTaskLands)
    {
        frames_.land(worker_peer_, output_chunk(), true);

        EXPECT_EQ(exchange_.finish_task(dispatch_.task_id), TaskEnd::Whole);
        EXPECT_EQ(bytes_of(second_), worker_bytes_);
        EXPECT_EQ(frames_.fenced_chunks(), 0u);
    }

    /** @brief Tests that a chunk of a task that was taken back writes nothing and is counted. */
    TEST_F(Small_TransferFrames, AChunkOfATaskThatIsNotOutWritesNothingAndIsCounted)
    {
        const std::vector<std::byte> before = bytes_of(second_);
        ASSERT_EQ(take_tasks().size(), 1u);

        frames_.land(worker_peer_, output_chunk(), true);

        EXPECT_EQ(frames_.fenced_chunks(), 1u);
        EXPECT_EQ(bytes_of(second_), before);
        EXPECT_EQ(directory_.alive_count(), 1u);
    }

    /** @brief Tests that a chunk past the end of its buffer ends the worker's session. */
    TEST_F(Small_TransferFrames, AChunkThatCannotFitClosesItsWorker)
    {
        Wire::BufferChunkMessage chunk = output_chunk();
        chunk.offset = 1;

        frames_.land(worker_peer_, chunk, true);

        EXPECT_EQ(departure_.statistics().closed_malformed, 1u);
        EXPECT_EQ(directory_.alive_count(), 0u);
        EXPECT_EQ(sink_.resubmitted(), std::vector<Node*>{node_.get()});
    }

    /** @brief Tests that the output of a task whose worker gave up does not count as whole. */
    TEST_F(Small_TransferFrames, AnAbortTakesBackWhatLanded)
    {
        frames_.land(worker_peer_, output_chunk(), true);

        frames_.abandon(worker_peer_, abort_at(dispatch_.outputs.at(0).version));

        EXPECT_EQ(exchange_.finish_task(dispatch_.task_id), TaskEnd::Incomplete);
    }

    /** @brief Tests that an abort of a version the task does not write changes nothing. */
    TEST_F(Small_TransferFrames, AnAbortOfAnotherVersionChangesNothing)
    {
        frames_.land(worker_peer_, output_chunk(), true);

        frames_.abandon(worker_peer_, abort_at(dispatch_.outputs.at(0).version + 1));

        EXPECT_EQ(exchange_.finish_task(dispatch_.task_id), TaskEnd::Whole);
    }
} // namespace OffloadTests
