/**************************************************************************/
/* test_socket_wait.cpp                                                   */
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
 * @file test_socket_wait.cpp
 * @brief Tests wait_any_readable(): which of several sockets it marks and when it gives up.
 * @see tests/extension/network_socket/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/network_socket/listener.hpp>
#include <SushiRuntime/network_socket/native_socket_handle.hpp>
#include <SushiRuntime/network_socket/socket.hpp>
#include <SushiRuntime/network_socket/socket_result.hpp>
#include <SushiRuntime/network_socket/socket_wait.hpp>

#include "loopback_link.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;
using namespace SushiRuntime::Distributed::Testing;

namespace
{
    /** @brief Opens a listener and two connected pairs on the IPv4 loopback. */
    class Medium_SocketWait : public ::testing::Test
    {
        protected:
            void SetUp() override
            {
                const SocketResult listening = listener_.listen(Endpoint{K_IPV4_LOOPBACK, 0}, 4);
                ASSERT_TRUE(listening.is_ok()) << describe(listening);
                for (LoopbackLink* const link : {&first_, &second_})
                {
                    const SocketResult opened =
                        open_link(listener_, listener_.local_endpoint(), *link);
                    ASSERT_TRUE(opened.is_ok()) << describe(opened);
                }
            }

            /** @brief Waits on both accepted ends, then on the listener. */
            SocketResult wait(std::chrono::milliseconds timeout)
            {
                const std::vector<NativeSocketHandle> handles{first_.server.native_handle(),
                                                              second_.server.native_handle(),
                                                              listener_.native_handle()};
                return wait_any_readable({handles.data(), handles.size()}, ready_, timeout);
            }

            /// @brief Accepts the two pairs, and whatever a test connects.
            Listener listener_;

            /// @brief The first pair.
            LoopbackLink first_;

            /// @brief The second pair.
            LoopbackLink second_;

            /// @brief What the last wait marked; it starts with entries of an earlier one.
            std::vector<bool> ready_{true, true, true, true, true};
    };
} // namespace

/** @brief Tests that a wait on silent sockets ends at its limit with nothing marked. */
TEST_F(Medium_SocketWait, AWaitOnSilentSocketsTimesOutWithNothingMarked)
{
    EXPECT_EQ(wait(K_SHORT_WAIT).status, SocketStatus::Timeout);

    EXPECT_EQ(ready_, (std::vector<bool>{false, false, false}));
}

/** @brief Tests that the socket whose bytes arrived is marked and the others are not. */
TEST_F(Medium_SocketWait, TheSocketWithBytesIsMarked)
{
    const std::vector<std::byte> byte(1);
    ASSERT_TRUE(second_.client.write_all({byte.data(), byte.size()}, K_EVENT_LIMIT).is_ok());

    ASSERT_TRUE(wait(K_EVENT_LIMIT).is_ok());

    EXPECT_EQ(ready_, (std::vector<bool>{false, true, false}));
}

/** @brief Tests that a socket whose other end closed is marked, since a read returns at once. */
TEST_F(Medium_SocketWait, ASocketThatEndedIsMarked)
{
    first_.client.close();

    ASSERT_TRUE(wait(K_EVENT_LIMIT).is_ok());

    EXPECT_EQ(ready_, (std::vector<bool>{true, false, false}));
}

/** @brief Tests that a listener with a connection to accept is marked. */
TEST_F(Medium_SocketWait, AListenerWithAConnectionIsMarked)
{
    Socket third;
    ASSERT_TRUE(third.connect(listener_.local_endpoint(), K_EVENT_LIMIT).is_ok());

    ASSERT_TRUE(wait(K_EVENT_LIMIT).is_ok());

    EXPECT_EQ(ready_, (std::vector<bool>{false, false, true}));
}
