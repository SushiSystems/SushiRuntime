/**************************************************************************/
/* test_split_progress.cpp                                                */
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
 * @file test_split_progress.cpp
 * @brief Tests SplitProgress, the shares of a split node and the parts it runs again.
 * @see tests/engine/task/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <optional>

#include <gtest/gtest.h>

#include <SushiRuntime/task/split_progress.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Graph;

namespace
{
    TEST(Small_SplitProgress, OnlyTheLastOfTheLocalEventAndTheRemotePartsEndsTheNode)
    {
        SplitProgress progress;
        progress.open();
        progress.add_remote();
        progress.add_remote();

        EXPECT_FALSE(progress.arrive());
        EXPECT_FALSE(progress.arrive());
        EXPECT_TRUE(progress.arrive());
    }

    TEST(Small_SplitProgress, ANodeReapedWithoutADispatchEndsAtOnce)
    {
        SplitProgress progress;

        EXPECT_TRUE(progress.arrive());
    }

    TEST(Small_SplitProgress, AQueuedRerunIsTakenOnce)
    {
        SplitProgress progress;
        progress.queue_rerun(2);

        ASSERT_TRUE(progress.has_reruns());
        EXPECT_EQ(progress.take_rerun(), std::optional<std::size_t>(2));
        EXPECT_FALSE(progress.has_reruns());
        EXPECT_EQ(progress.take_rerun(), std::nullopt);
    }
} // namespace
