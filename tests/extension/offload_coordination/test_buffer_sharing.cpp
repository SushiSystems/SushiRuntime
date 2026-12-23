/**************************************************************************/
/* test_buffer_sharing.cpp                                                */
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
 * @file test_buffer_sharing.cpp
 * @brief Tests BufferSharing: which handles workers may pull, and who hears that one is gone.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <vector>

#include <gtest/gtest.h>

#include <SushiLog/log/log_level.hpp>

#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/test_runner/log_capture.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/recording_transport_events.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include <SushiRuntime/offload_coordination/buffer_sharing.hpp>

#include "offload_rig.hpp"
#include "support/worker_wire.hpp"

namespace OffloadTests
{
    /** @brief Shares and retires buffers of a master with one registered worker. */
    class Small_BufferSharing : public OffloadRig
    {
        protected:
            /** @brief Returns the frames of one type a worker received up to now. */
            std::vector<RecordedFrame> frames_at(const RecordingTransportEvents& events,
                                                 MessageType type)
            {
                executor_->run_all();
                return events.frames_of(type);
            }

            /// @brief The unit under test.
            BufferSharing sharing_{buffers_, producers_, directory_, *master_};
    };

    /** @brief Tests that a buffer of this machine can be looked up by a worker's pull. */
    TEST_F(Small_BufferSharing, ABufferOfThisMachineIsShared)
    {
        const GlobalHandle handle = handles_.place(unshared_.data());
        ASSERT_FALSE(buffers_.lookup(handle).has_value());

        sharing_.share(handle, sizeof(Storage));

        ASSERT_TRUE(buffers_.lookup(handle).has_value());
        EXPECT_EQ(buffers_.lookup(handle)->size_bytes, sizeof(Storage));
    }

    /** @brief Tests that a buffer another machine owns is left to it, with one WARN. */
    TEST_F(Small_BufferSharing, ABufferOfAnotherMachineIsNotSharedAndOneLineSaysSo)
    {
        const TestRunner::LogCapture log;
        const GlobalHandle foreign(1, 1, HandleKind::Buffer, HandleFlags::None, 1, 40);

        sharing_.share(foreign, sizeof(Storage));

        EXPECT_FALSE(buffers_.lookup(foreign).has_value());
        EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Warn, "machine 1 was not shared"));
    }

    /** @brief Tests that every worker is told to drop its copies of a buffer that is gone. */
    TEST_F(Small_BufferSharing, ARetiredBufferIsReleasedOnEveryWorker)
    {
        connect_second_worker();
        const GlobalHandle handle = handles_.place(first_.data());

        sharing_.retire(handle);

        EXPECT_FALSE(buffers_.lookup(handle).has_value());
        const std::vector<RecordedFrame> at_first =
            frames_at(worker_events_, MessageType::BufferRelease);
        const std::vector<RecordedFrame> at_second =
            frames_at(second_events_, MessageType::BufferRelease);
        ASSERT_EQ(at_first.size(), 1u);
        ASSERT_EQ(at_second.size(), 1u);
        EXPECT_EQ(
            TestSupport::WorkerWire::decode<Wire::BufferReleaseMessage>(at_first[0]).id, handle);
        EXPECT_EQ(
            TestSupport::WorkerWire::decode<Wire::BufferReleaseMessage>(at_second[0]).id, handle);
    }

    /** @brief Tests that no record keeps the producer of a buffer that is gone. */
    TEST_F(Small_BufferSharing, ARetiredBufferHasNoProducerAnyMore)
    {
        const GlobalHandle handle = handles_.place(first_.data());
        const BufferHandle shared = *buffers_.lookup(handle);
        const sushi_ptr<Node> node = make_sushi<Node>();
        producers_.record_local(span<const BufferHandle>(&shared, 1), node.get());
        ASSERT_TRUE(producers_.producer_of(handle).has_value());

        sharing_.retire(handle);

        EXPECT_FALSE(producers_.producer_of(handle).has_value());
    }

    /** @brief Tests that a buffer no worker could hold is retired without a frame. */
    TEST_F(Small_BufferSharing, ABufferThatWasNotSharedIsRetiredWithoutAFrame)
    {
        sharing_.retire(handles_.place(unshared_.data()));

        EXPECT_TRUE(frames_at(worker_events_, MessageType::BufferRelease).empty());
    }
} // namespace OffloadTests
