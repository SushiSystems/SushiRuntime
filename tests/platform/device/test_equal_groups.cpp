/**************************************************************************/
/* test_equal_groups.cpp                                                  */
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
 * @file test_equal_groups.cpp
 * @brief Tests number_equal_groups(): the group each key of a list falls in.
 * @see tests/platform/device/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/device/equal_groups.hpp>

using SushiRuntime::Internal::Device::number_equal_groups;

namespace
{
    /** @brief One list of keys and the group of each. */
    struct GroupRow
    {
        std::vector<int> keys;           /**< The keys, such as the platforms of a device list. */
        std::vector<std::size_t> groups; /**< The group of each key. */
    };
} // namespace

class Small_EqualGroups : public ::testing::TestWithParam<GroupRow>
{
};

/** @brief Tests that equal keys fall in one group, numbered by where the group first appears. */
TEST_P(Small_EqualGroups, EqualKeysShareTheGroupOfTheFirstOfThem)
{
    EXPECT_EQ(number_equal_groups(GetParam().keys), GetParam().groups);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_EqualGroups,
                         ::testing::Values(GroupRow{{}, {}}, GroupRow{{4}, {0}},
                                           GroupRow{{4, 4}, {0, 0}}, GroupRow{{7, 3, 7}, {0, 1, 0}},
                                           GroupRow{{7, 3, 3, 7, 1}, {0, 1, 1, 0, 2}}));
