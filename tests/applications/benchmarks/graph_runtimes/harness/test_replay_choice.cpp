/**************************************************************************/
/* test_replay_choice.cpp                                                 */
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
 * @file test_replay_choice.cpp
 * @brief Tests the names of the layouts a replay row asks for and the layouts of an ablation.
 * @author Mustafa Garip
 */

#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "replay_choice.hpp"

using namespace GraphRuntimes;

/** @brief Tests that every layout of the ablation is parsed back from its own name. */
TEST(Small_ReplayChoice, EveryLayoutIsParsedBackFromItsName)
{
    for (const ReplayLayout& layout : layouts_to_run("all", Workload::FanOut))
    {
        const std::optional<ReplayLayout> parsed = parse_layout(layout_name(layout));

        ASSERT_TRUE(parsed.has_value()) << layout_name(layout);
        EXPECT_EQ(parsed->kind, layout.kind);
        EXPECT_EQ(parsed->lanes, layout.lanes);
    }
}

/** @brief Tests that a lane count outside the ablation is named and parsed too. */
TEST(Small_ReplayChoice, AnyLaneCountIsALayout)
{
    const std::optional<ReplayLayout> parsed = parse_layout("lanes_37");

    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->kind, ReplayLayoutKind::Lanes);
    EXPECT_EQ(parsed->lanes, 37u);
    EXPECT_EQ(layout_name(*parsed), "lanes_37");
}

/** @brief Tests that a name that states no lane count is refused. */
TEST(Small_ReplayChoice, ANameWithNoLaneCountIsRefused)
{
    EXPECT_FALSE(parse_layout("lanes_").has_value());
    EXPECT_FALSE(parse_layout("lanes_0").has_value());
    EXPECT_FALSE(parse_layout("lanes_-2").has_value());
    EXPECT_FALSE(parse_layout("two").has_value());
}

/** @brief Tests that all gives a chain the runtime's own layout alone, since it has one lane. */
TEST(Small_ReplayChoice, AChainRunsOneLayoutUnderAll)
{
    const std::vector<ReplayLayout> layouts = layouts_to_run("all", Workload::Chain);

    ASSERT_EQ(layouts.size(), 1u);
    EXPECT_EQ(layouts[0].kind, ReplayLayoutKind::Raced);
}

/** @brief Tests that a named layout is run on every workload, also on a chain. */
TEST(Small_ReplayChoice, ANamedLayoutIsTheOneRun)
{
    const std::vector<ReplayLayout> layouts = layouts_to_run("one_lane", Workload::Chain);

    ASSERT_EQ(layouts.size(), 1u);
    EXPECT_EQ(layouts[0].kind, ReplayLayoutKind::OneLane);
}
