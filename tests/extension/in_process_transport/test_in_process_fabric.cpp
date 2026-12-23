/**************************************************************************/
/* test_in_process_fabric.cpp                                             */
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
 * @file test_in_process_fabric.cpp
 * @brief Tests InProcessFabric: what a fault policy and a cut link do to the frames.
 * @see tests/extension/in_process_transport/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/in_process_transport/in_process_fabric.hpp>
#include <SushiRuntime/in_process_transport/in_process_transport.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/recording_transport_events.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include "support/executor_fabric.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using TestSupport::ExecutorFabric;

namespace
{
    /** @brief Number of frames the flushing tests hold. */
    constexpr std::uint8_t K_HELD_FRAMES = 8;

    /** @brief Returns a policy that does one thing to every PING and delivers the rest. */
    FaultPolicy pings_get(FaultAction action)
    {
        return [action](const FaultedFrame& frame)
        {
            return frame.type == MessageType::Ping ? action : FaultAction::Deliver;
        };
    }

    /** @brief Queues a control frame at one endpoint; the caller settles the link. */
    void queue(Transport& from, PeerID to, MessageType type, std::uint8_t mark = 0)
    {
        const std::vector<std::byte> payload{static_cast<std::byte>(mark)};
        EXPECT_EQ(from.send(to, type, {payload.data(), payload.size()}), SendStatus::Queued);
    }

    /** @brief Returns the types of the frames an endpoint received, in order. */
    std::vector<MessageType> types_of(const RecordingTransportEvents& events)
    {
        std::vector<MessageType> types;
        for (const RecordedFrame& frame : events.frames())
            types.push_back(frame.type);
        return types;
    }

    /** @brief Returns the marks held PINGs arrive with after a flush with @p seed. */
    std::vector<std::uint8_t> marks_after_flush(std::uint64_t seed)
    {
        ExecutorFabric link;
        link.start_master();
        link.start_worker_recording();
        link.fabric().set_fault_policy(pings_get(FaultAction::Hold));
        for (std::uint8_t mark = 0; mark < K_HELD_FRAMES; ++mark)
            queue(*link.master(), link.master_peer(), MessageType::Ping, mark);
        link.settle();
        link.fabric().flush_held(seed);
        link.settle();

        std::vector<std::uint8_t> marks;
        for (const RecordedFrame& frame : link.worker_events().frames())
            marks.push_back(std::to_integer<std::uint8_t>(frame.payload.at(0)));
        return marks;
    }

    /** @brief Holds one link whose endpoints both record what reaches them. */
    class Small_InProcessFabric : public ::testing::Test
    {
        protected:
            /** @brief Connects the two endpoints. */
            void SetUp() override
            {
                link_.start_master();
                link_.start_worker_recording();
                ASSERT_EQ(link_.worker_events().connected().size(), 1u);
            }

            /** @brief Sends a control frame from the master and settles. */
            void send_to_worker(MessageType type)
            {
                queue(*link_.master(), link_.master_peer(), type);
                link_.settle();
            }

            /** @brief Sends a control frame from the worker and settles. */
            void send_to_master(MessageType type)
            {
                queue(*link_.worker(), link_.worker_events().connected().back(), type);
                link_.settle();
            }

            /// @brief The link under test; no thread runs in it.
            ExecutorFabric link_;
    };
} // namespace

/** @brief Tests that a dropped frame is gone and the one after it arrives. */
TEST_F(Small_InProcessFabric, ADroppedFrameNeverArrives)
{
    link_.fabric().set_fault_policy(pings_get(FaultAction::Drop));

    send_to_worker(MessageType::Ping);
    send_to_worker(MessageType::Pong);

    EXPECT_EQ(types_of(link_.worker_events()), std::vector<MessageType>{MessageType::Pong});
}

/** @brief Tests that a duplicated frame arrives twice, before the frame sent after it. */
TEST_F(Small_InProcessFabric, ADuplicatedFrameArrivesTwice)
{
    link_.fabric().set_fault_policy(pings_get(FaultAction::Duplicate));

    send_to_worker(MessageType::Ping);
    send_to_worker(MessageType::Pong);

    EXPECT_EQ(types_of(link_.worker_events()),
              (std::vector<MessageType>{MessageType::Ping, MessageType::Ping, MessageType::Pong}));
}

/** @brief Tests that a held frame waits, is counted, and arrives with the flush. */
TEST_F(Small_InProcessFabric, AHeldFrameArrivesWithTheFlush)
{
    link_.fabric().set_fault_policy(pings_get(FaultAction::Hold));
    send_to_worker(MessageType::Ping);
    EXPECT_EQ(link_.fabric().held_count(), 1u);
    EXPECT_TRUE(link_.worker_events().frames().empty());

    link_.fabric().flush_held();
    link_.settle();

    EXPECT_EQ(link_.fabric().held_count(), 0u);
    EXPECT_EQ(types_of(link_.worker_events()), std::vector<MessageType>{MessageType::Ping});
}

/** @brief Tests that a flush without a seed delivers in the order the frames were held. */
TEST(Small_InProcessFabricFlush, AFlushWithoutASeedKeepsTheOrder)
{
    EXPECT_EQ(marks_after_flush(0), (std::vector<std::uint8_t>{0, 1, 2, 3, 4, 5, 6, 7}));
}

/** @brief Tests that a seed changes the order and gives the same order again. */
TEST(Small_InProcessFabricFlush, AFlushWithASeedReplaysItsOwnOrder)
{
    const std::vector<std::uint8_t> shuffled = marks_after_flush(5);

    EXPECT_EQ(shuffled.size(), std::size_t{K_HELD_FRAMES});
    EXPECT_NE(shuffled, marks_after_flush(0));
    EXPECT_EQ(shuffled, marks_after_flush(5));
}

/** @brief Tests that a cut link loses frames both ways and neither side hears of a loss. */
TEST_F(Small_InProcessFabric, ACutLinkLosesFramesBothWaysAndTellsNeitherSide)
{
    link_.fabric().set_partitioned(0, true);

    send_to_worker(MessageType::Ping);
    send_to_master(MessageType::Pong);

    EXPECT_TRUE(link_.worker_events().frames().empty());
    EXPECT_TRUE(link_.master_events().frames().empty());
    EXPECT_TRUE(link_.worker_events().losses().empty());
    EXPECT_TRUE(link_.master_events().losses().empty());
}

/** @brief Tests that a restored link carries the next frame over the same connection. */
TEST_F(Small_InProcessFabric, ARestoredLinkCarriesFramesOnTheSameConnection)
{
    link_.fabric().set_partitioned(0, true);
    send_to_worker(MessageType::Ping);
    link_.fabric().set_partitioned(0, false);

    send_to_worker(MessageType::Pong);

    EXPECT_EQ(types_of(link_.worker_events()), std::vector<MessageType>{MessageType::Pong});
    EXPECT_EQ(link_.worker_events().connected().size(), 1u);
}

/** @brief Tests what a policy is told of a frame of each direction. */
TEST_F(Small_InProcessFabric, APolicySeesTheWayTheWorkerAndTheFrame)
{
    std::vector<FrameDirection> ways;
    std::vector<MessageType> types;
    std::vector<std::size_t> sizes;
    link_.fabric().set_fault_policy(
        [&](const FaultedFrame& frame)
        {
            EXPECT_EQ(frame.worker_index, 0u);
            ways.push_back(frame.direction);
            types.push_back(frame.type);
            sizes.push_back(frame.payload.size());
            return FaultAction::Deliver;
        });

    send_to_worker(MessageType::Ping);
    send_to_master(MessageType::Pong);

    EXPECT_EQ(ways, (std::vector<FrameDirection>{FrameDirection::MasterToWorker,
                                                 FrameDirection::WorkerToMaster}));
    EXPECT_EQ(types, (std::vector<MessageType>{MessageType::Ping, MessageType::Pong}));
    EXPECT_EQ(sizes, (std::vector<std::size_t>{1, 1}));
}

/** @brief Tests that the fabric counts its workers and numbers them as they are made. */
TEST_F(Small_InProcessFabric, WorkersAreNumberedAsTheyAreMade)
{
    const std::shared_ptr<InProcessTransport> second =
        InProcessTransport::make_worker(link_.fabric());

    EXPECT_EQ(link_.fabric().worker_count(), 2u);
    EXPECT_EQ(link_.worker()->worker_index(), 0u);
    EXPECT_EQ(second->worker_index(), 1u);
}
