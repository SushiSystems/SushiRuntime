/**************************************************************************/
/* test_run_work_scope.cpp                                                */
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
 * @file test_run_work_scope.cpp
 * @brief Tests RunWorkScope, which marks a thread while it executes work of a run.
 * @author Mustafa Garip
 * @see tests/engine/task/README.md
 */

#include <gtest/gtest.h>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/task/run_work_scope.hpp>

using SushiRuntime::Internal::Graph::RunWorkScope;

/** @brief Tests that the thread stays marked until the outermost scope ends. */
TEST(Small_RunWorkScope, MarksTheThreadUntilTheOutermostScopeEnds)
{
    constexpr bool K_MARKED = SR_ENABLE_ASSERTIONS != 0;
    EXPECT_FALSE(RunWorkScope::is_open());
    {
        const RunWorkScope outer;
        {
            const RunWorkScope inner;
            EXPECT_EQ(RunWorkScope::is_open(), K_MARKED);
        }
        EXPECT_EQ(RunWorkScope::is_open(), K_MARKED);
    }
    EXPECT_FALSE(RunWorkScope::is_open());
}
