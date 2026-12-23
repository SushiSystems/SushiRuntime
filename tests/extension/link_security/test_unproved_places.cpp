/**************************************************************************/
/* test_unproved_places.cpp                                               */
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
 * @file test_unproved_places.cpp
 * @brief Tests place_to_give_up(): whose connection leaves a full set.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/unproved_places.hpp>

using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Holds a full set, the address that arrives and the place that is given up. */
    struct PlaceRow
    {
        const char* meaning;              /**< Names the case in a test report. */
        std::vector<std::string> holders; /**< The addresses in the set, the oldest first. */
        const char* newcomer;             /**< The address of the connection that arrives. */
        std::size_t given_up;             /**< The index of the connection that leaves. */
    };

    /** @brief Names a row by its meaning in a test report. */
    std::string name_of(const ::testing::TestParamInfo<PlaceRow>& info)
    {
        return info.param.meaning;
    }

    const PlaceRow K_PLACES[] = {
        {"OldestOfTheAddressWithTheMost", {"b", "a", "a", "a"}, "c", 1},
        {"NewcomerCountsForItsAddress", {"a", "b"}, "b", 1},
        {"OldestOfAllWhenEveryAddressHoldsOne", {"a", "b", "c"}, "d", 0},
        {"OldestOfTwoAddressesWithTheSameCount", {"b", "a", "a", "b"}, "c", 0},
        {"OldestOfTheOneAddress", {"a", "a", "a"}, "a", 0},
    };
} // namespace

/** @brief Runs a test once per full set. */
class Small_UnprovedPlacesTest : public ::testing::TestWithParam<PlaceRow>
{
};

/** @brief Tests that the address with the most connections gives up its oldest one. */
TEST_P(Small_UnprovedPlacesTest, PlaceToGiveUpIsTheOldestOfTheAddressWithTheMost)
{
    const PlaceRow& row = GetParam();

    EXPECT_EQ(place_to_give_up({row.holders.data(), row.holders.size()}, row.newcomer),
              row.given_up);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_UnprovedPlacesTest, ::testing::ValuesIn(K_PLACES), name_of);
