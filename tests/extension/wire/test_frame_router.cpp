/**************************************************************************/
/* test_frame_router.cpp                                                  */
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
 * @file test_frame_router.cpp
 * @brief Tests FrameRouter: who receives a frame that decodes, and one that does not.
 * @see tests/extension/wire/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/wire/frame_router.hpp>
#include <SushiRuntime/wire/message_router.hpp>
#include <SushiRuntime/wire/wire_codec.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Names the peer each frame of this file comes from. */
    constexpr PeerID K_PEER{4};

    /** @brief Holds the flag byte each frame of this file carries. */
    constexpr std::uint8_t K_FLAGS = 1;

    /** @brief Routes frames to a handler of WELCOME that records them. */
    class Small_FrameRouter : public ::testing::Test
    {
        protected:
            /** @brief Sets the handler of WELCOME. */
            void SetUp() override
            {
                router_.on<Wire::WelcomeMessage>(
                    [this](PeerID peer, std::uint8_t flags, Wire::WelcomeMessage& message)
                    {
                        peers_.push_back(peer);
                        flags_.push_back(flags);
                        worker_ids_.push_back(message.worker_id);
                    });
            }

            /** @brief Routes the bytes as a frame of one type. */
            Wire::RouteStatus route(MessageType type, const std::vector<std::byte>& payload)
            {
                return router_.route(K_PEER, type, K_FLAGS,
                                     span<const std::byte>(payload.data(), payload.size()));
            }

            /// @brief The peer of each WELCOME.
            std::vector<PeerID> peers_;

            /// @brief The flag byte of each WELCOME.
            std::vector<std::uint8_t> flags_;

            /// @brief The worker id each WELCOME carried.
            std::vector<std::uint32_t> worker_ids_;

            /// @brief Each frame that did not decode.
            std::vector<Wire::MalformedFrame> refused_;

            /// @brief The unit under test.
            Wire::FrameRouter router_{[this](PeerID, const Wire::MalformedFrame& frame)
                                      {
                                          refused_.push_back(frame);
                                      }};
    };
} // namespace

/** @brief Tests that a handler gets the message decoded, with the peer and the flags. */
TEST_F(Small_FrameRouter, AFrameReachesTheHandlerOfItsTypeDecoded)
{
    Wire::WelcomeMessage welcome;
    welcome.worker_id = 12;
    std::vector<std::byte> payload;
    ASSERT_EQ(welcome.encode(payload), Wire::CodecStatus::Ok);

    EXPECT_EQ(route(MessageType::Welcome, payload), Wire::RouteStatus::Delivered);

    EXPECT_EQ(peers_, std::vector<PeerID>{K_PEER});
    EXPECT_EQ(flags_, std::vector<std::uint8_t>{K_FLAGS});
    EXPECT_EQ(worker_ids_, std::vector<std::uint32_t>{12});
    EXPECT_TRUE(refused_.empty());
}

/** @brief Tests that a payload cut short goes to the refusal, which names it, and nowhere else. */
TEST_F(Small_FrameRouter, APayloadThatDoesNotDecodeReachesOnlyTheRefusal)
{
    EXPECT_EQ(route(MessageType::Welcome, std::vector<std::byte>(3)), Wire::RouteStatus::Delivered);

    EXPECT_TRUE(peers_.empty());
    ASSERT_EQ(refused_.size(), 1u);
    EXPECT_EQ(refused_[0].type, MessageType::Welcome);
    EXPECT_EQ(refused_[0].length, 3u);
    EXPECT_FALSE(refused_[0].decoded.ok());
}

/** @brief Tests that a type nobody handles is reported to the caller and decoded by nobody. */
TEST_F(Small_FrameRouter, ATypeWithoutAHandlerIsReported)
{
    EXPECT_EQ(route(MessageType::Ping, {}), Wire::RouteStatus::Unhandled);

    EXPECT_TRUE(peers_.empty());
    EXPECT_TRUE(refused_.empty());
}
