/**************************************************************************/
/* test_part_cost.cpp                                                     */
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
 * @file test_part_cost.cpp
 * @brief Tests CostTerm and PartCost: exact counts, sums over a partition, and equality.
 * @see tests/foundation/machine/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/machine/cost_term.hpp>
#include <SushiRuntime/machine/part_cost.hpp>
#include <SushiRuntime/machine/split_part.hpp>

using namespace SushiRuntime;

/** @brief Tests that the trapezoid term of rows 3 to 6 counts 3 + 4 + 5 + 6 units. */
TEST(Small_CostTerm, TheSlopeTermSumsTheUnitIndices)
{
    const CostTerm term{0, 0, 2};

    EXPECT_EQ(term.value_of(SplitPart{0, 3, 7, 0, 1}), 36u);
    EXPECT_EQ(term.value_of(SplitPart{0, 3, 6, 0, 1}), 24u);
}

/** @brief Tests that an empty part counts nothing, its fixed term included. */
TEST(Small_CostTerm, AnEmptyPartCountsNothing)
{
    EXPECT_EQ((CostTerm{5, 3, 2}).value_of(SplitPart{0, 4, 4, 0, 1}), 0u);
}

/** @brief Tests that the parts of an uneven cut sum to the whole for the linear and slope terms. */
TEST(Small_PartCost, APartitionSumsToTheWhole)
{
    const PartCost cost{CostTerm{0, 7, 3}, CostTerm{0, 16, 1}};
    const std::vector<SplitPart> parts = {
        {0, 0, 1, 0, 4}, {0, 1, 6, 1, 4}, {0, 6, 13, 2, 4}, {0, 13, 20, 3, 4}};
    const SplitPart whole{0, 0, 20, 0, 1};

    std::uint64_t operations = 0;
    std::uint64_t bytes = 0;
    for (const SplitPart& part : parts)
    {
        operations += cost.operations_of(part);
        bytes += cost.bytes_of(part);
    }

    // 7 * 20 + 3 * 190 and 16 * 20 + 190, where 0 + 1 + ... + 19 = 190.
    EXPECT_EQ(operations, 710u);
    EXPECT_EQ(bytes, 510u);
    EXPECT_EQ(operations, cost.operations_of(whole));
    EXPECT_EQ(bytes, cost.bytes_of(whole));
}

/** @brief Tests that the fixed term is paid once per non-empty part. */
TEST(Small_PartCost, TheFixedTermIsPaidOncePerPart)
{
    const PartCost cost{CostTerm{100, 1, 0}, CostTerm{}};

    EXPECT_EQ(cost.operations_of(SplitPart{0, 0, 5, 0, 2}) + cost.operations_of(SplitPart{0, 5, 10, 1, 2}),
              cost.operations_of(SplitPart{0, 0, 10, 0, 1}) + 100u);
}

/** @brief Tests that a cost differs from another in each of its six counts, and states nothing when all are zero. */
TEST(Small_PartCost, EqualityComparesEveryTerm)
{
    const PartCost base{CostTerm{1, 2, 3}, CostTerm{4, 5, 6}};

    EXPECT_EQ(base, (PartCost{CostTerm{1, 2, 3}, CostTerm{4, 5, 6}}));
    EXPECT_NE(base, (PartCost{CostTerm{9, 2, 3}, CostTerm{4, 5, 6}}));
    EXPECT_NE(base, (PartCost{CostTerm{1, 9, 3}, CostTerm{4, 5, 6}}));
    EXPECT_NE(base, (PartCost{CostTerm{1, 2, 9}, CostTerm{4, 5, 6}}));
    EXPECT_NE(base, (PartCost{CostTerm{1, 2, 3}, CostTerm{9, 5, 6}}));
    EXPECT_NE(base, (PartCost{CostTerm{1, 2, 3}, CostTerm{4, 9, 6}}));
    EXPECT_NE(base, (PartCost{CostTerm{1, 2, 3}, CostTerm{4, 5, 9}}));
    EXPECT_TRUE(base.is_stated());
    EXPECT_FALSE(PartCost{}.is_stated());
}
