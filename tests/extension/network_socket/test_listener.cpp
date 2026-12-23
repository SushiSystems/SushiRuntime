/**************************************************************************/
/* test_listener.cpp                                                      */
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
 * @file test_listener.cpp
 * @brief Tests Listener: binding, the wait for a connection and what an accepted one carries.
 * @see tests/extension/network_socket/README.md
 * @author Mustafa Garip
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiLog/log/log_capture.hpp>
#include <SushiLog/log/log_level.hpp>

#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/network_socket/listener.hpp>
#include <SushiRuntime/network_socket/socket.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>

#include "loopback_link.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using namespace SushiRuntime::Distributed::Testing;

namespace
{
    /** @brief Opens a listener on the IPv4 loopback with an ephemeral port. */
    class Medium_ListenerTest : public ::testing::Test
    {
        protected:
            void SetUp() override
            {
                const SocketResult listening = listener_.listen(Endpoint{K_IPV4_LOOPBACK, 0}, 4);
                ASSERT_TRUE(listening.is_ok()) << describe(listening);
            }

            /// @brief The listener under test.
            Listener listener_;
    };
} // namespace

/** @brief Checks that a bind address without a host is refused before the OS is asked. */
TEST(Small_ListenerTest, ABindAddressWithoutAHostIsRefused)
{
    Listener listener;

    const SocketResult refused = listener.listen(Endpoint{std::string(), 0}, 4);

    EXPECT_EQ(refused.status, SocketStatus::InvalidArgument) << describe(refused);
    EXPECT_EQ(refused.cause, "the bind address has no host");
    EXPECT_FALSE(listener.is_open());
}

/** @brief Checks that a listener that is open refuses a second address and keeps its first. */
TEST_F(Medium_ListenerTest, AnOpenListenerKeepsItsAddress)
{
    const Endpoint first = listener_.local_endpoint();

    const SocketResult refused = listener_.listen(Endpoint{K_IPV4_LOOPBACK, 0}, 4);

    EXPECT_EQ(refused.status, SocketStatus::InvalidArgument) << describe(refused);
    EXPECT_EQ(listener_.local_endpoint().to_string(), first.to_string());
    EXPECT_TRUE(listener_.is_open());
}

/** @brief Checks that an accept with no client returns Timeout and opens nothing. */
TEST_F(Medium_ListenerTest, AnIdleAcceptTimesOut)
{
    Socket nobody;

    const SocketResult waited = listener_.accept(nobody, K_SHORT_WAIT);

    EXPECT_EQ(waited.status, SocketStatus::Timeout) << describe(waited);
    EXPECT_FALSE(nobody.is_open());
}

/** @brief Binds a port twice and expects the refusal to name the port and the OS cause. */
TEST_F(Medium_ListenerTest, BindInUseNamesPortAndCause)
{
    Listener second;

    const SocketResult refused = second.listen(listener_.local_endpoint(), 4);

    ASSERT_EQ(refused.status, SocketStatus::Failed) << describe(refused);
    EXPECT_FALSE(second.is_open());
    EXPECT_STREQ(refused.operation, "bind");
    EXPECT_NE(refused.os_error, 0);
    EXPECT_FALSE(refused.cause.empty());
    EXPECT_EQ(refused.address, listener_.local_endpoint().to_string());
    const std::string line = describe(refused);
    const std::string port = ":" + std::to_string(listener_.local_endpoint().port);
    EXPECT_NE(line.find(port), std::string::npos) << line;
    EXPECT_NE(line.find(refused.cause), std::string::npos) << line;
}

/** @brief Checks that a refused TCP_NODELAY on accept is logged once and the connection stands. */
TEST_F(Medium_ListenerTest, ARefusedNoDelayOnAcceptIsLoggedOnceAndTheConnectionStands)
{
    SushiLog::LogCapture capture;
    Socket client;
    Socket server;
    ASSERT_TRUE(client.connect(listener_.local_endpoint(), K_EVENT_LIMIT).is_ok());

    const SocketResult accepted = listener_.accept(server, K_EVENT_LIMIT, refuse_option);

    ASSERT_TRUE(accepted.is_ok()) << describe(accepted);
    EXPECT_TRUE(server.is_open());
    const std::vector<SushiLog::CapturedRecord> records = capture.records();
    ASSERT_EQ(records.size(), 1u);
    EXPECT_EQ(records[0].level, SushiLog::LogLevel::Warn);
    EXPECT_NE(records[0].message.find("a client of " + listener_.local_endpoint().to_string()),
              std::string::npos)
        << records[0].message;
    EXPECT_NE(records[0].message.find("(os error 4242)"), std::string::npos) << records[0].message;
}

/** @brief Checks that a listener bound to ::1 reports ::1 as its host. */
TEST(Medium_IPv6ListenerTest, AListenerReportsItsLoopbackHost)
{
    Listener listener;
    const SocketResult listening = listener.listen(Endpoint{K_IPV6_LOOPBACK, 0}, 4);
    if (!listening.is_ok())
        GTEST_SKIP() << "This machine has no IPv6 loopback: " << describe(listening);

    EXPECT_EQ(listener.local_endpoint().host, K_IPV6_LOOPBACK);
}
