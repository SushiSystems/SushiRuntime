/**************************************************************************/
/* test_socket_result.cpp                                                 */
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
 * @file test_socket_result.cpp
 * @brief Tests describe(), the words for how a socket call ended.
 * @see tests/extension/network_socket/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/network_socket/socket_result.hpp>

using namespace SushiRuntime::Distributed;

TEST(Small_SocketResultTest, DescribeNamesTheCallTheAddressTheCauseAndTheError)
{
    SocketResult result;
    result.status = SocketStatus::Failed;
    result.os_error = 98;
    result.operation = "bind";
    result.cause = "address in use";
    result.address = "10.0.0.7:7070";

    EXPECT_EQ(describe(result), "bind 10.0.0.7:7070: address in use (os error 98)");
}

TEST(Small_SocketResultTest, DescribeLeavesOutWhatTheCallDidNotGive)
{
    SocketResult result;
    result.status = SocketStatus::Timeout;
    result.operation = "recv";
    result.cause = to_text(SocketStatus::Timeout);

    EXPECT_EQ(describe(result), "recv: timed out");
}
