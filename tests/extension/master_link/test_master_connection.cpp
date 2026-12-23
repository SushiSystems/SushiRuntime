/**************************************************************************/
/* test_master_connection.cpp                                             */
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
 * @file test_master_connection.cpp
 * @brief Tests MasterConnection: the open connection, its name and the wait for its end.
 * @see tests/extension/master_link/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <thread>

#include <gtest/gtest.h>

#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/master_link/master_connection.hpp>

using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Names the first connection of a test. */
    constexpr PeerID K_FIRST{3};

    /** @brief Names the connection that follows it. */
    constexpr PeerID K_SECOND{4};

    /** @brief Asks for the state now, without waiting. */
    constexpr std::chrono::milliseconds K_NO_WAIT{0};
} // namespace

/** @brief Tests that a log line can name an open connection by its address. */
TEST(Small_MasterConnection, AnOpenConnectionIsNamedByItsAddress)
{
    MasterConnection connection;

    connection.open(K_FIRST, "10.0.0.1:7000");

    EXPECT_EQ(connection.endpoint_of(K_FIRST), "10.0.0.1:7000");
}

/** @brief Tests that a connection that ended is named by its number. */
TEST(Small_MasterConnection, AConnectionThatEndedIsNamedByItsNumber)
{
    MasterConnection connection;
    connection.open(K_FIRST, "10.0.0.1:7000");

    connection.close(K_FIRST);

    EXPECT_EQ(connection.endpoint_of(K_FIRST), "(peer 3)");
}

/** @brief Tests that the late end of an earlier connection leaves the open one open. */
TEST(Small_MasterConnection, TheLateEndOfAnEarlierConnectionLeavesTheOpenOne)
{
    MasterConnection connection;
    connection.open(K_FIRST, "10.0.0.1:7000");
    connection.open(K_SECOND, "10.0.0.2:7000");

    connection.close(K_FIRST);

    EXPECT_EQ(connection.endpoint_of(K_SECOND), "10.0.0.2:7000");
    EXPECT_FALSE(connection.wait_until_closed(K_SECOND, K_NO_WAIT));
}

/** @brief Tests that a wait tells a connection that is open from one that has ended. */
TEST(Small_MasterConnection, AWaitTellsAnOpenConnectionFromOneThatEnded)
{
    MasterConnection connection;
    connection.open(K_FIRST, "10.0.0.1:7000");
    EXPECT_FALSE(connection.wait_until_closed(K_FIRST, K_NO_WAIT));

    connection.close(K_FIRST);

    EXPECT_TRUE(connection.wait_until_closed(K_FIRST, K_NO_WAIT));
}

/** @brief Tests that the end of a connection wakes a thread that waits for it. */
TEST(Medium_MasterConnection, TheEndOfAConnectionWakesTheThreadThatWaits)
{
    MasterConnection connection;
    connection.open(K_FIRST, "10.0.0.1:7000");
    std::thread closer(
        [&connection]
        {
            connection.close(K_FIRST);
        });

    const bool is_closed = connection.wait_until_closed(K_FIRST, std::chrono::seconds(5));
    closer.join();

    EXPECT_TRUE(is_closed);
}
