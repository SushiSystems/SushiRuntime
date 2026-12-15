/**************************************************************************/
/* test_row_plan.cpp                                                      */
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
 * @file test_row_plan.cpp
 * @brief Tests the rows plan_rows() gives each path of a runtime, and their order.
 * @author Mustafa Garip
 */

#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "row_plan.hpp"

using namespace GraphRuntimes;

namespace
{
    /** @brief Returns options that run @p workload at size 16 alone. */
    RunOptions one_size_of(Workload workload)
    {
        RunOptions options;
        options.workloads = {workload};
        options.size = 16;
        return options;
    }
} // namespace

/** @brief Tests that a rebuild row is made per variant of its path, in the each shape. */
TEST(Small_RowPlan, ARebuildRowIsMadePerVariantInTheEachShape)
{
    const std::vector<RowPlan> rows = plan_rows(
        one_size_of(Workload::Rebuild),
        {{"graph", {RebuildVariant::Reuse, RebuildVariant::Rebuild}}});

    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].variant, RebuildVariant::Reuse);
    EXPECT_EQ(rows[1].variant, RebuildVariant::Rebuild);
    EXPECT_EQ(rows[0].shape, CallShape::Each);
    EXPECT_EQ(rows[1].shape, CallShape::Each);
}

/** @brief Tests that a path offering no rebuild variant has no rebuild row. */
TEST(Small_RowPlan, APathWithNoVariantHasNoRebuildRow)
{
    EXPECT_TRUE(plan_rows(one_size_of(Workload::Rebuild), {{"stream", {}}}).empty());
}

/** @brief Tests that a workload other than rebuild runs in both shapes with no variant. */
TEST(Small_RowPlan, AnotherWorkloadRunsInBothShapes)
{
    const std::vector<RowPlan> rows = plan_rows(one_size_of(Workload::Chain), {{"stream", {}}});

    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].shape, CallShape::Steps);
    EXPECT_EQ(rows[1].shape, CallShape::Each);
    EXPECT_FALSE(rows[0].variant.has_value());
}

/** @brief Tests that rows run size by size, every path of one size before the next size. */
TEST(Small_RowPlan, EveryPathOfOneSizeRunsBeforeTheNextSize)
{
    RunOptions options;
    options.workloads = {Workload::Chain};

    const std::vector<RowPlan> rows = plan_rows(options, {{"stream", {}}, {"graph", {}}});

    ASSERT_EQ(rows.size(), 16u);
    EXPECT_EQ(rows[1].path, 0u);
    EXPECT_EQ(rows[2].path, 1u);
    EXPECT_EQ(rows[3].workload.size, 1u);
    EXPECT_EQ(rows[4].workload.size, 16u);
}

/** @brief Tests that the variant column names a rebuild variant, and none elsewhere. */
TEST(Small_RowPlan, TheVariantColumnNamesTheVariantOrNone)
{
    EXPECT_EQ(std::string(variant_column(RebuildVariant::Reuse)), "reuse");
    EXPECT_EQ(std::string(variant_column(std::nullopt)), "none");
}
