/**************************************************************************/
/* test_guarded_events.cpp                                                */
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
 * @file test_guarded_events.cpp
 * @brief Tests GuardedEvents: an event that throws costs its peer, and one ERROR names it.
 * @see tests/extension/frame_transport/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiLog/log/log_level.hpp>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/test_runner/log_capture.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/recording_transport_events.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/frame_transport/guarded_events.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Names the peer of every event in this file. */
    constexpr PeerID K_PEER{6};

    /** @brief Throws out of every event: an exception with words, or a plain number. */
    class ThrowingEvents final : public TransportEvents
    {
        public:
            /** @brief Throws std::runtime_error. */
            void on_peer_connected(PeerID, const PeerDescription&) override
            {
                throw std::runtime_error("no room");
            }

            /** @brief Throws an exception that is no std::exception. */
            void on_frame(PeerID, MessageType, std::uint8_t, span<const std::byte>) override
            {
                throw 7;
            }

            /** @brief Throws std::runtime_error. */
            void on_peer_lost(PeerID, const PeerLoss&) override
            {
                throw std::runtime_error("lost twice");
            }

            /** @brief Throws std::runtime_error. */
            void on_peer_refused(const PeerRefusal&) override
            {
                throw std::runtime_error("refused twice");
            }

            /** @brief Throws std::runtime_error. */
            void on_connect_abandoned(const std::string&) override
            {
                throw std::runtime_error("nobody left");
            }
    };
} // namespace

/** @brief Tests that events that return are passed on whole and cause no loss. */
TEST(Small_GuardedEvents, EventsThatReturnArePassedOnAndCauseNoLoss)
{
    RecordingTransportEvents receiver;
    GuardedEvents events(receiver);
    const std::vector<std::byte> payload(3);

    EXPECT_FALSE(events.connected(K_PEER, PeerDescription{"here"}).has_value());
    EXPECT_FALSE(events
                     .frame(K_PEER, "here", MessageType::Ping, 1,
                            span<const std::byte>(payload.data(), payload.size()))
                     .has_value());
    events.lost(K_PEER, "here", PeerLoss());
    PeerRefusal refusal;
    refusal.cause = PeerRefusalCause::TimedOut;
    events.refused(refusal);
    events.abandoned("the master is gone");

    EXPECT_EQ(receiver.connected(), std::vector<PeerID>{K_PEER});
    ASSERT_EQ(receiver.frames().size(), 1u);
    EXPECT_EQ(receiver.frames()[0].type, MessageType::Ping);
    EXPECT_EQ(receiver.frames()[0].flags, 1u);
    EXPECT_EQ(receiver.frames()[0].payload, payload);
    EXPECT_EQ(receiver.losses().size(), 1u);
    ASSERT_EQ(receiver.refusals().size(), 1u);
    EXPECT_EQ(receiver.refusals()[0].cause, PeerRefusalCause::TimedOut);
    EXPECT_EQ(receiver.abandoned(), std::vector<std::string>{"the master is gone"});
}

/** @brief Tests that a connection event that throws ends the connection it announced. */
TEST(Small_GuardedEvents, AConnectionEventThatThrowsIsALossWithItsWords)
{
    const TestRunner::LogCapture log;
    ThrowingEvents receiver;

    const std::optional<PeerLoss> loss =
        GuardedEvents(receiver).connected(K_PEER, PeerDescription{"here"});

    ASSERT_TRUE(loss.has_value());
    EXPECT_EQ(loss->cause, PeerLossCause::HandlerFailed);
    EXPECT_EQ(loss->text, "no room");
    EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Error, "from here (peer 6) threw 'no room'"));
}

/** @brief Tests that a frame handler that throws no std::exception ends its peer as well. */
TEST(Small_GuardedEvents, AFrameHandlerThatThrowsAnythingIsALoss)
{
    const TestRunner::LogCapture log;
    ThrowingEvents receiver;

    const std::optional<PeerLoss> loss =
        GuardedEvents(receiver).frame(K_PEER, "here", MessageType::Ping, 0, {});

    ASSERT_TRUE(loss.has_value());
    EXPECT_EQ(loss->cause, PeerLossCause::HandlerFailed);
    EXPECT_FALSE(loss->text.empty());
    EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Error, "handler of PING (0 bytes)"));
}

/** @brief Tests that an event with no connection left to end cannot end the process. */
TEST(Small_GuardedEvents, AnEventWithNoConnectionThatThrowsIsOnlyLogged)
{
    const TestRunner::LogCapture log;
    ThrowingEvents receiver;
    GuardedEvents events(receiver);

    events.lost(K_PEER, "here", PeerLoss());
    events.refused(PeerRefusal());
    events.abandoned("the master is gone");

    EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Error, "lost twice"));
    EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Error, "refused twice"));
    EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Error, "nobody left"));
    EXPECT_EQ(log.count_at(SushiLog::LogLevel::Error), 3u);
}
