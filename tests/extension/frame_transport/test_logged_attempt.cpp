/**************************************************************************/
/* test_logged_attempt.cpp                                                */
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
 * @file test_logged_attempt.cpp
 * @brief Tests is_logged_attempt(): the first failure of a loop is logged, then every tenth.
 * @see tests/extension/frame_transport/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/frame_transport/logged_attempt.hpp>

using namespace SushiRuntime::Distributed;

/** @brief Tests which of the first thirty failures of a loop are logged. */
TEST(Small_LoggedAttempt, TheFirstFailureAndEveryTenthAreLogged)
{
    std::vector<std::uint64_t> logged;
    for (std::uint64_t attempt = 1; attempt <= 30; ++attempt)
        if (is_logged_attempt(attempt))
            logged.push_back(attempt);

    EXPECT_EQ(logged, (std::vector<std::uint64_t>{1, 10, 20, 30}));
}
