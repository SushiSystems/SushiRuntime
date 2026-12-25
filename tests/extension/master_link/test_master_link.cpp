/**************************************************************************/
/* test_master_link.cpp                                                   */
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
 * @file test_master_link.cpp
 * @brief Tests MasterLink: its handshake, watch and heartbeat on a ManualClock, and its thread.
 * @see tests/extension/master_link/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiLog/log/log_level.hpp>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/in_process_transport/in_process_transport.hpp>
#include <SushiRuntime/master_link/master_link.hpp>
#include <SushiRuntime/test_runner/log_capture.hpp>
#include <SushiRuntime/transport/recording_transport_events.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>

#include "support/executor_fabric.hpp"
#include "support/worker_wire.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using namespace TestSupport::WorkerWire;
using std::chrono::milliseconds;

namespace
{
    /** @brief Holds the name the master gives the worker in WELCOME. */
    constexpr std::uint32_t K_WORKER_ID = 1;

    /** @brief Holds a step of the fabric's clock that passes the delay before a worker reconnects. */
    constexpr std::uint64_t K_RECONNECT_NS = 2'000'000;

    /** @brief Holds the time every manual clock starts at, in nanoseconds. */
    constexpr std::uint64_t K_START_NS = 3'600'000'000'000ull;

    /** @brief Returns what a worker named "worker-a" with two kernels says of itself. */
    Wire::WorkerRegistration worker_a()
    {
        Wire::WorkerRegistration worker;
        worker.build_id = "build-1";
        worker.facts.name = "worker-a";
        worker.operations = {OperationID(7), OperationID(9)};
        worker.max_jobs = 16;
        worker.cache_budget = 4096;
        return worker;
    }

    /** @brief Returns options without a probe and with a heartbeat every 10 ms. */
    MasterLinkOptions link_options()
    {
        MasterLinkOptions options;
        options.heartbeat_interval = milliseconds(10);
        return options;
    }

    /** @brief Returns the GOODBYE of a master that leaves for @p reason. */
    Wire::GoodbyeMessage goodbye_for(Wire::GoodbyeReason reason)
    {
        Wire::GoodbyeMessage goodbye;
        goodbye.reason = reason;
        return goodbye;
    }

    /** @brief Holds a link over an in-process transport whose master end records. */
    class LinkRig
    {
        public:
            /** @brief Builds the link on @p clock with @p options. */
            LinkRig(const Clock& clock, MasterLinkOptions options)
                : link_(*fabric_.worker(), worker_, std::move(options), clock)
            {
                fabric_.start_master();
                fabric_.start_worker_recording();
            }

            /** @brief Returns the name the worker end gives its connection to the master. */
            PeerID peer()
            {
                return fabric_.worker_events().connected().back();
            }

            /** @brief Returns the frames of one type that reached the master end, in order. */
            std::vector<RecordedFrame> sent(MessageType type)
            {
                fabric_.settle();
                return fabric_.master_events().frames_of(type);
            }

            /** @brief Returns how many connections the master end saw closed. */
            std::size_t closed_count()
            {
                fabric_.settle();
                return fabric_.master_events().losses().size();
            }

            /** @brief Returns the REGISTER messages sent so far. */
            std::vector<Wire::WorkerRegistration> registers()
            {
                std::vector<Wire::WorkerRegistration> messages;
                for (const RecordedFrame& frame : sent(MessageType::Register))
                    messages.push_back(decode<Wire::WorkerRegistration>(frame));
                return messages;
            }

            /** @brief Connects the link and answers with the WELCOME of a session. */
            LinkChange register_master(std::uint64_t session_id, std::uint32_t liveness_ms)
            {
                link_.on_connected(peer());
                return link_.on_welcome(
                    peer(), welcome_of(PeerID{K_WORKER_ID}, session_id, liveness_ms, 4096));
            }

            /** @brief Carries what the link sends to a master end that records. */
            TestSupport::ExecutorFabric fabric_;

            /** @brief What the link says of its worker. */
            const Wire::WorkerRegistration worker_ = worker_a();

            /** @brief The link under test. */
            MasterLink link_;
    };

    /** @brief Returns a refusal of the given cause by the master a worker looks for. */
    PeerRefusal refusal_of(PeerRefusalCause cause)
    {
        PeerRefusal refusal;
        refusal.cause = cause;
        refusal.endpoint = "10.0.0.7:7419";
        return refusal;
    }

    /** @brief Builds a link on a clock the test moves. */
    class Small_MasterLink : public ::testing::Test
    {
        protected:
            /** @brief Builds the rig with the default options. */
            Small_MasterLink() : clock_(K_START_NS), rig_(clock_, link_options())
            {
            }

            /** @brief Moves the clock by @p step. */
            void advance(milliseconds step)
            {
                clock_.advance(static_cast<std::uint64_t>(
                    std::chrono::duration_cast<std::chrono::nanoseconds>(step).count()));
            }

            ManualClock clock_;  /**< Moves only when the test says. */
            LinkRig rig_;        /**< The link and its transport. */
    };
} // namespace

/** @brief Tests that a new connection sends what the worker says of itself. */
TEST_F(Small_MasterLink, AConnectionSendsRegister)
{
    rig_.link_.on_connected(rig_.peer());

    ASSERT_EQ(rig_.registers().size(), 1u);
    EXPECT_EQ(rig_.registers()[0].facts.name, "worker-a");
    EXPECT_EQ(rig_.registers()[0].build_id, "build-1");
    EXPECT_EQ(rig_.registers()[0].operations, rig_.worker_.operations);
    EXPECT_EQ(rig_.registers()[0].max_jobs, 16u);
    EXPECT_EQ(rig_.registers()[0].cache_budget, 4096u);
    EXPECT_FALSE(rig_.link_.master().has_value()) << "the link is not registered yet";
    EXPECT_EQ(rig_.link_.registrations(), 0u);
}

/** @brief Tests that WELCOME registers the link and brings the session's chunk size. */
TEST_F(Small_MasterLink, AWelcomeRegistersTheLink)
{
    rig_.link_.on_connected(rig_.peer());

    EXPECT_EQ(rig_.link_.on_welcome(rig_.peer(),
                                    welcome_of(PeerID{K_WORKER_ID}, 7, 5000, 4096)),
              LinkChange::RegisteredNewSession);

    EXPECT_EQ(rig_.link_.registrations(), 1u);
    EXPECT_EQ(rig_.link_.chunk_bytes(), 4096u);
    EXPECT_EQ(rig_.link_.end(), LinkEnd::Running);
    ASSERT_TRUE(rig_.link_.master().has_value());
    EXPECT_EQ(*rig_.link_.master(), rig_.peer());
}

/** @brief Tests that a second WELCOME on a connection changes nothing. */
TEST_F(Small_MasterLink, ASecondWelcomeIsIgnored)
{
    rig_.register_master(7, 0);

    EXPECT_EQ(rig_.link_.on_welcome(rig_.peer(), welcome_of(PeerID{K_WORKER_ID}, 8, 0, 8192)),
              LinkChange::None);

    EXPECT_EQ(rig_.link_.registrations(), 1u);
    EXPECT_EQ(rig_.link_.chunk_bytes(), 4096u);
}

/** @brief Tests that REGISTER goes out again when no WELCOME came within an interval. */
TEST_F(Small_MasterLink, ALinkWithNoWelcomeSendsRegisterAgain)
{
    rig_.link_.on_connected(rig_.peer());
    rig_.link_.step();
    ASSERT_EQ(rig_.registers().size(), 1u);

    advance(milliseconds(10));
    rig_.link_.step();

    EXPECT_EQ(rig_.registers().size(), 2u);
}

/** @brief Tests that an ended link stops its transport, so it connects no more. */
TEST_F(Small_MasterLink, AnEndedLinkStopsItsTransport)
{
    ASSERT_EQ(rig_.link_.on_connect_abandoned("gave up"), LinkChange::Ended);

    rig_.link_.step();
    rig_.link_.step();

    EXPECT_EQ(rig_.fabric_.worker()->send(rig_.peer(), MessageType::Ping, {}), SendStatus::Stopped);
    rig_.fabric_.advance(K_RECONNECT_NS);
    EXPECT_EQ(rig_.fabric_.master_events().connected().size(), 1u) << "the stopped transport connected again";
}

/** @brief Tests that a connection made after the link ended is closed and gets no REGISTER. */
TEST_F(Small_MasterLink, AConnectionAfterTheEndIsClosed)
{
    ASSERT_EQ(rig_.link_.on_connect_abandoned("gave up"), LinkChange::Ended);

    rig_.link_.on_connected(rig_.peer());

    EXPECT_TRUE(rig_.registers().empty());
    EXPECT_GE(rig_.closed_count(), 1u) << "the master end still sees the connection open";
}

/** @brief Tests that a worker answers PING only once WELCOME registered it. */
TEST_F(Small_MasterLink, PingGetsNoPongBeforeRegistration)
{
    Wire::PingMessage early;
    early.token = 98;
    Wire::PingMessage registered;
    registered.token = 99;

    // The master registered this worker on REGISTER, but its WELCOME has not arrived.
    rig_.link_.on_connected(rig_.peer());
    rig_.link_.on_ping(rig_.peer(), early);
    EXPECT_TRUE(rig_.sent(MessageType::Pong).empty())
        << "a link that is not registered told the master it is alive";

    rig_.link_.on_welcome(rig_.peer(), welcome_of(PeerID{K_WORKER_ID}, 7, 0, 4096));
    rig_.link_.on_ping(rig_.peer(), registered);

    const std::vector<RecordedFrame> pongs = rig_.sent(MessageType::Pong);
    ASSERT_EQ(pongs.size(), 1u);
    EXPECT_EQ(decode<Wire::PongMessage>(pongs[0]).token, 99u);
}

/** @brief Tests that the PONG carries the free memory the probe reports. */
TEST_F(Small_MasterLink, ThePongCarriesTheFreeMemoryOfTheProbe)
{
    MasterLinkOptions options = link_options();
    options.free_memory_probe = []
    {
        return std::uint64_t{12345};
    };
    LinkRig rig(clock_, std::move(options));
    rig.register_master(7, 0);
    Wire::PingMessage ping;
    ping.token = 5;

    rig.link_.on_ping(rig.peer(), ping);

    ASSERT_EQ(rig.sent(MessageType::Pong).size(), 1u);
    EXPECT_EQ(decode<Wire::PongMessage>(rig.sent(MessageType::Pong)[0]).free_mem,
              12345u);
}

/** @brief Tests that a registered link sends a HEARTBEAT every interval, carrying the probe. */
TEST_F(Small_MasterLink, ARegisteredLinkSendsAHeartbeatEveryInterval)
{
    MasterLinkOptions options = link_options();
    options.heartbeat_probe = []
    {
        Wire::HeartbeatMessage heartbeat;
        heartbeat.queue_depth = 3;
        heartbeat.oldest_held_task_id = 42;
        return heartbeat;
    };
    LinkRig rig(clock_, std::move(options));
    rig.register_master(7, 0);

    rig.link_.step();
    EXPECT_TRUE(rig.sent(MessageType::Heartbeat).empty());

    advance(milliseconds(10));
    rig.link_.step();

    const std::vector<RecordedFrame> beats = rig.sent(MessageType::Heartbeat);
    ASSERT_EQ(beats.size(), 1u);
    EXPECT_EQ(decode<Wire::HeartbeatMessage>(beats[0]).queue_depth, 3u);
    EXPECT_EQ(decode<Wire::HeartbeatMessage>(beats[0]).oldest_held_task_id, 42u);

    rig.link_.step();
    EXPECT_EQ(rig.sent(MessageType::Heartbeat).size(), 1u)
        << "the next heartbeat is an interval away";
}

/** @brief Tests that a master silent past its liveness timeout is closed, and may come back. */
TEST_F(Small_MasterLink, ASilentMasterIsClosedAndTheLinkMayReconnect)
{
    rig_.register_master(7, 40);

    advance(milliseconds(41));
    rig_.link_.step();

    ASSERT_EQ(rig_.closed_count(), 1u) << "a silent master was never closed";
    EXPECT_EQ(rig_.link_.on_lost(rig_.peer(), PeerLoss{PeerLossCause::ClosedLocally, ""}),
              LinkChange::Disconnected);
    EXPECT_EQ(rig_.link_.end(), LinkEnd::Running) << "a lost master ended a link that may reconnect";
}

/** @brief Tests that a frame from the master keeps its silence from being counted. */
TEST_F(Small_MasterLink, AFrameFromTheMasterRestartsTheSilence)
{
    rig_.register_master(7, 40);

    advance(milliseconds(30));
    rig_.link_.note_frame(rig_.peer());
    advance(milliseconds(30));
    rig_.link_.step();

    EXPECT_EQ(rig_.closed_count(), 0u) << "60 ms after the start is only 30 ms of silence";
}

/** @brief Tests that a new master session is told from a known one, and counted as a reconnect. */
TEST_F(Small_MasterLink, ANewSessionIsToldFromAKnownOne)
{
    EXPECT_EQ(rig_.register_master(7, 0), LinkChange::RegisteredNewSession);
    rig_.link_.on_lost(rig_.peer(), PeerLoss{});

    EXPECT_EQ(rig_.register_master(7, 0), LinkChange::Registered)
        << "the same session after a reconnect is not a new one";
    rig_.link_.on_lost(rig_.peer(), PeerLoss{});

    EXPECT_EQ(rig_.register_master(8, 0), LinkChange::RegisteredNewSession);
    EXPECT_EQ(rig_.link_.registrations(), 3u);
    EXPECT_EQ(rig_.link_.reconnects(), 2u);
}

/** @brief Tests that the worker's own close after GOODBYE does not end it as MasterLost. */
TEST_F(Small_MasterLink, ALossAfterGoodbyeIsTheWorkersOwn)
{
    rig_.register_master(7, 0);

    rig_.link_.say_goodbye();

    const std::vector<RecordedFrame> goodbyes = rig_.sent(MessageType::Goodbye);
    ASSERT_EQ(goodbyes.size(), 1u);
    EXPECT_EQ(decode<Wire::GoodbyeMessage>(goodbyes[0]).reason, Wire::GoodbyeReason::Shutdown);
    EXPECT_EQ(rig_.link_.on_lost(rig_.peer(), PeerLoss{}), LinkChange::None);
    EXPECT_EQ(rig_.link_.on_connect_abandoned("gave up"), LinkChange::None);
    EXPECT_EQ(rig_.link_.end(), LinkEnd::Running);

    rig_.link_.stop();
    EXPECT_EQ(rig_.link_.end(), LinkEnd::Stopped);
}

/**
 * @brief Tests that the link closes the connection of a master that left in order, unwarned.
 *
 * A worker warned of a lost master at the end of every run that had gone well.
 */
TEST_F(Small_MasterLink, Regression_AMasterThatSaysGoodbyeIsNotLost)
{
    const TestRunner::LogCapture log;
    rig_.register_master(7, 0);

    rig_.link_.on_goodbye(rig_.peer(), goodbye_for(Wire::GoodbyeReason::Detach));

    EXPECT_EQ(rig_.closed_count(), 1u) << "the link left the connection open";
    EXPECT_EQ(rig_.link_.on_lost(rig_.peer(), PeerLoss{}), LinkChange::Disconnected);
    EXPECT_EQ(rig_.link_.end(), LinkEnd::Running) << "a worker that reconnects waits for a master";
    EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 0u);
}

/** @brief Tests that a GOODBYE before WELCOME closes the connection without a warning. */
TEST_F(Small_MasterLink, AGoodbyeBeforeWelcomeWarnsNobody)
{
    const TestRunner::LogCapture log;
    rig_.link_.on_connected(rig_.peer());

    rig_.link_.on_goodbye(rig_.peer(), goodbye_for(Wire::GoodbyeReason::Detach));

    EXPECT_EQ(rig_.closed_count(), 1u);
    EXPECT_EQ(rig_.link_.on_lost(rig_.peer(), PeerLoss{}), LinkChange::None);
    EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 0u);
}

/** @brief Tests that a link whose master said GOODBYE plans no further heartbeat to it. */
TEST_F(Small_MasterLink, NoHeartbeatIsDueAfterAGoodbye)
{
    rig_.register_master(7, 0);

    rig_.link_.on_goodbye(rig_.peer(), goodbye_for(Wire::GoodbyeReason::Detach));

    EXPECT_FALSE(rig_.link_.step().has_value());
    EXPECT_FALSE(rig_.link_.master().has_value());
}

/** @brief Tests that a master that gives this worker up is lost, and the line says why. */
TEST_F(Small_MasterLink, AGoodbyeForLivenessIsALossWithItsReason)
{
    const TestRunner::LogCapture log;
    rig_.register_master(7, 0);

    rig_.link_.on_goodbye(rig_.peer(), goodbye_for(Wire::GoodbyeReason::Liveness));
    rig_.link_.on_lost(rig_.peer(), PeerLoss{});

    EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Warn, "lost: it said GOODBYE (liveness)"));
}

/** @brief Tests that a GOODBYE on another connection than the open one changes nothing. */
TEST_F(Small_MasterLink, AGoodbyeOnAnotherConnectionChangesNothing)
{
    rig_.register_master(7, 0);

    rig_.link_.on_goodbye(PeerID{99}, goodbye_for(Wire::GoodbyeReason::Detach));

    EXPECT_EQ(rig_.closed_count(), 0u);
    ASSERT_TRUE(rig_.link_.master().has_value());
    EXPECT_EQ(*rig_.link_.master(), rig_.peer());
}

/** @brief Tests that a loss before WELCOME ends nothing and is logged with the master's REJECT. */
TEST_F(Small_MasterLink, ALossBeforeWelcomeNamesTheRejectThatCameBefore)
{
    const TestRunner::LogCapture log;
    Wire::RejectMessage busy;
    busy.reason = Wire::RejectReason::Busy;
    busy.text = "come back later";
    rig_.link_.on_connected(rig_.peer());
    rig_.link_.on_reject(rig_.peer(), busy);

    EXPECT_EQ(rig_.link_.on_lost(rig_.peer(), PeerLoss{}), LinkChange::None);

    EXPECT_EQ(rig_.link_.end(), LinkEnd::Running);
    EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 1u);
    EXPECT_TRUE(
        log.has_message(SushiLog::LogLevel::Warn, "it takes no more peers (come back later)"));
}

/** @brief Tests that a master that never registers the worker writes one line in ten losses. */
TEST_F(Small_MasterLink, ALoopOfLossesBeforeWelcomeWritesOneLineInTen)
{
    const TestRunner::LogCapture log;

    for (int connection = 0; connection < 19; ++connection)
    {
        rig_.link_.on_connected(rig_.peer());
        rig_.link_.on_lost(rig_.peer(), PeerLoss{});
    }

    EXPECT_EQ(log.count_at(SushiLog::LogLevel::Warn), 2u) << "the first loss and the tenth";
}

/** @brief Tests that a refused connection is logged with its address and its cause. */
TEST_F(Small_MasterLink, ARefusalIsLoggedWithItsAddressAndCause)
{
    const TestRunner::LogCapture log;

    rig_.link_.on_refused(refusal_of(PeerRefusalCause::WrongProof));

    EXPECT_TRUE(
        log.has_message(SushiLog::LogLevel::Warn, "10.0.0.7:7419: it holds another secret"));
    EXPECT_EQ(rig_.link_.end(), LinkEnd::Running) << "the transport decides whether to try again";
}

namespace
{
    /** @brief Holds the last refusal of a worker that never registered and its end. */
    struct EndRow
    {
        const char* meaning;    /**< Names the refusal in a test report. */
        PeerRefusalCause cause; /**< The cause of the last refusal. */
        LinkEnd end;            /**< How the link ends once the transport gives up. */
        const char* remedy;     /**< A part of the line that says what to do. */
    };

    /** @brief Names a row by its refusal in a test report. */
    std::string name_of_end(const ::testing::TestParamInfo<EndRow>& info)
    {
        return info.param.meaning;
    }

    const EndRow K_ENDS[] = {
        {"WrongProof", PeerRefusalCause::WrongProof, LinkEnd::RejectedAuthentication,
         "the same secret file"},
        {"VersionMismatch", PeerRefusalCause::VersionMismatch, LinkEnd::ProtocolMismatch,
         "from one commit"},
        {"NotAHandshake", PeerRefusalCause::NotAHandshake, LinkEnd::ProtocolMismatch,
         "from one commit"},
        {"TimedOut", PeerRefusalCause::TimedOut, LinkEnd::MasterUnreachable, "its port is open"},
        {"ConnectionEnded", PeerRefusalCause::ConnectionEnded, LinkEnd::MasterUnreachable,
         "its port is open"},
    };
} // namespace

/** @brief Runs a test once per cause of the last refusal. */
class Small_MasterLinkEnd : public ::testing::TestWithParam<EndRow>
{
};

/** @brief Tests that an abandoned connect ends the link by its last refusal and says what to do. */
TEST_P(Small_MasterLinkEnd, AnAbandonedConnectEndsByTheLastRefusal)
{
    const TestRunner::LogCapture log;
    ManualClock clock(K_START_NS);
    LinkRig rig(clock, link_options());
    rig.link_.on_refused(refusal_of(GetParam().cause));

    EXPECT_EQ(rig.link_.on_connect_abandoned("gave up after 3 s"), LinkChange::Ended);

    EXPECT_EQ(rig.link_.end(), GetParam().end);
    EXPECT_EQ(log.count_at(SushiLog::LogLevel::Error), 1u);
    EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Error, "gave up after 3 s"));
    EXPECT_TRUE(log.has_message(SushiLog::LogLevel::Error, GetParam().remedy));
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_MasterLinkEnd, ::testing::ValuesIn(K_ENDS), name_of_end);

/** @brief Tests that a transport that gave up without a refusal ends the link by its past. */
TEST_F(Small_MasterLink, AnAbandonedConnectEndsByWhetherTheLinkEverRegistered)
{
    EXPECT_EQ(rig_.link_.on_connect_abandoned("gave up"), LinkChange::Ended);
    EXPECT_EQ(rig_.link_.end(), LinkEnd::MasterUnreachable);

    ManualClock clock(K_START_NS);
    LinkRig registered(clock, link_options());
    registered.register_master(7, 0);
    registered.link_.on_lost(registered.peer(), PeerLoss{});
    EXPECT_EQ(registered.link_.on_connect_abandoned("gave up"), LinkChange::Ended);
    EXPECT_EQ(registered.link_.end(), LinkEnd::MasterLost);
}

/** @brief Tests that a connection that proved the secret clears the refusal before it. */
TEST_F(Small_MasterLink, AConnectionClearsTheRefusalBeforeIt)
{
    rig_.link_.on_refused(refusal_of(PeerRefusalCause::WrongProof));
    rig_.register_master(7, 0);
    rig_.link_.on_lost(rig_.peer(), PeerLoss{});

    EXPECT_EQ(rig_.link_.on_connect_abandoned("gave up"), LinkChange::Ended);

    EXPECT_EQ(rig_.link_.end(), LinkEnd::MasterLost);
}

namespace
{
    /** @brief Holds why a master said GOODBYE and how a link that connects no more then ends. */
    struct GoodbyeRow
    {
        const char* meaning;        /**< Names the reason in a test report. */
        Wire::GoodbyeReason reason; /**< The reason in the GOODBYE. */
        LinkEnd end;                /**< How the link ends. */
        std::size_t errors;         /**< How many ERROR lines that end writes. */
    };

    /** @brief Names a row by its reason in a test report. */
    std::string name_of_goodbye(const ::testing::TestParamInfo<GoodbyeRow>& info)
    {
        return info.param.meaning;
    }

    const GoodbyeRow K_GOODBYES[] = {
        {"Detach", Wire::GoodbyeReason::Detach, LinkEnd::MasterLeft, 0},
        {"Shutdown", Wire::GoodbyeReason::Shutdown, LinkEnd::MasterLeft, 0},
        {"Liveness", Wire::GoodbyeReason::Liveness, LinkEnd::MasterLost, 1},
    };
} // namespace

/** @brief Runs a test once per reason a master says GOODBYE for. */
class Small_MasterLinkGoodbye : public ::testing::TestWithParam<GoodbyeRow>
{
};

/** @brief Tests that a master that left is no master lost, unless it gave this worker up. */
TEST_P(Small_MasterLinkGoodbye, AnAbandonedConnectEndsByTheReasonOfTheGoodbye)
{
    const TestRunner::LogCapture log;
    ManualClock clock(K_START_NS);
    LinkRig rig(clock, link_options());
    rig.register_master(7, 0);
    rig.link_.on_goodbye(rig.peer(), goodbye_for(GetParam().reason));
    rig.link_.on_lost(rig.peer(), PeerLoss{});

    EXPECT_EQ(rig.link_.on_connect_abandoned("reconnecting is off"), LinkChange::Ended);

    EXPECT_EQ(rig.link_.end(), GetParam().end);
    EXPECT_EQ(log.count_at(SushiLog::LogLevel::Error), GetParam().errors);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_MasterLinkGoodbye, ::testing::ValuesIn(K_GOODBYES),
                         name_of_goodbye);

/** @brief Tests that the GOODBYE of one connection says nothing about the next one. */
TEST_F(Small_MasterLink, AConnectionClearsTheGoodbyeBeforeIt)
{
    rig_.register_master(7, 0);
    rig_.link_.on_goodbye(rig_.peer(), goodbye_for(Wire::GoodbyeReason::Detach));
    rig_.link_.on_lost(rig_.peer(), PeerLoss{});
    rig_.register_master(8, 0);
    rig_.link_.on_lost(rig_.peer(), PeerLoss{});

    EXPECT_EQ(rig_.link_.on_connect_abandoned("gave up"), LinkChange::Ended);

    EXPECT_EQ(rig_.link_.end(), LinkEnd::MasterLost);
}

/** @brief Tests that a refusal the worker meets after the GOODBYE decides how the link ends. */
TEST_F(Small_MasterLink, ARefusalAfterTheGoodbyeDecidesTheEnd)
{
    rig_.register_master(7, 0);
    rig_.link_.on_goodbye(rig_.peer(), goodbye_for(Wire::GoodbyeReason::Detach));
    rig_.link_.on_lost(rig_.peer(), PeerLoss{});
    rig_.link_.on_refused(refusal_of(PeerRefusalCause::WrongProof));

    EXPECT_EQ(rig_.link_.on_connect_abandoned("gave up"), LinkChange::Ended);

    EXPECT_EQ(rig_.link_.end(), LinkEnd::RejectedAuthentication);
}

/** @brief Tests that the thread sends heartbeats on the machine clock and stop() joins it. */
TEST(Medium_MasterLinkThread, TheThreadSendsHeartbeatsUntilStopped)
{
    SteadyClock clock;
    InProcessFabric fabric;
    RecordingTransportEvents master_events;
    RecordingTransportEvents worker_events;
    const std::shared_ptr<InProcessTransport> master = InProcessTransport::make_master(fabric);
    const std::shared_ptr<InProcessTransport> worker = InProcessTransport::make_worker(fabric);
    ASSERT_TRUE(master->start(master_events).is_ok());
    ASSERT_TRUE(worker->start(worker_events).is_ok());
    ASSERT_TRUE(worker_events.wait_for_connections(1, std::chrono::seconds(30)));
    const PeerID peer = worker_events.connected().back();
    const Wire::WorkerRegistration registration = worker_a();
    MasterLinkOptions options = link_options();
    options.heartbeat_interval = milliseconds(2);
    MasterLink link(*worker, registration, std::move(options), clock);
    link.on_connected(peer);
    link.on_welcome(peer, welcome_of(PeerID{K_WORKER_ID}, 7, 0, 4096));

    link.start();
    const bool is_beating = master_events.wait_for_frames(MessageType::Heartbeat, 2,
                                                         std::chrono::seconds(30));
    link.stop();
    worker->stop();
    master->stop();

    EXPECT_TRUE(is_beating) << "the thread never sent two heartbeats";
    EXPECT_EQ(link.end(), LinkEnd::Stopped);
}
