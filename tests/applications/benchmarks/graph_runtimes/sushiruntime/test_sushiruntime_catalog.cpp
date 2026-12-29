/**************************************************************************/
/* test_sushiruntime_catalog.cpp                                          */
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
 * @file test_sushiruntime_catalog.cpp
 * @brief Tests the rows SushiRuntime's side of the comparison measures.
 * @author Mustafa Garip
 */

#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include "sushiruntime_catalog.hpp"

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

/** @brief Tests that one chain size gives each of the three layers both call shapes. */
TEST(Small_SushiRuntimeCatalog, AChainSizeGivesEveryLayerBothShapes)
{
    SushiRuntimeCatalog catalog;

    const std::vector<RunnerCase> rows = catalog.cases(one_size_of(Workload::Chain));

    ASSERT_EQ(rows.size(), 6u);
    EXPECT_EQ(rows[0].label.path, "scheduler");
    EXPECT_EQ(rows[1].label.shape, CallShape::Each);
    EXPECT_EQ(rows[2].label.path, "chain");
    EXPECT_EQ(rows[5].label.path, "replay");
    EXPECT_EQ(rows[5].label.variant, "none");
    EXPECT_EQ(rows[5].label.runtime, "sushiruntime");
}

/**
 * @brief Tests that one rebuild size gives each layer a reuse, an update and a rebuild row, and
 *        the replay a record and a handed row.
 */
TEST(Small_SushiRuntimeCatalog, ARebuildSizeGivesEveryLayerThreeVariantsAndTheReplayTwoMore)
{
    SushiRuntimeCatalog catalog;

    const std::vector<RunnerCase> rows = catalog.cases(one_size_of(Workload::Rebuild));

    ASSERT_EQ(rows.size(), 11u);
    EXPECT_EQ(rows[0].label.variant, "reuse");
    EXPECT_EQ(rows[1].label.variant, "update");
    EXPECT_EQ(rows[2].label.variant, "rebuild");
    EXPECT_EQ(rows[2].label.shape, CallShape::Each);
    EXPECT_EQ(rows[6].label.path, "replay");
    EXPECT_EQ(rows[9].label.path, "replay");
    EXPECT_EQ(rows[9].label.variant, "record");
    EXPECT_EQ(rows[10].label.path, "replay");
    EXPECT_EQ(rows[10].label.variant, "handed");
}

/**
 * @brief Tests that every layout gives the replay of a wavefront a row each, and the others one.
 */
TEST(Small_SushiRuntimeCatalog, EveryLayoutGivesAReplayARowEach)
{
    SushiRuntimeCatalog catalog;
    RunOptions options = one_size_of(Workload::Wavefront);
    options.layout = "all";
    options.launch_nodes = 32;

    const std::vector<RunnerCase> rows = catalog.cases(options);

    ASSERT_EQ(rows.size(), 4u + 2u * layouts_to_run("all", Workload::Wavefront).size());
    EXPECT_FALSE(rows[3].label.replay.has_value());
    ASSERT_TRUE(rows[5].label.replay.has_value());
    EXPECT_EQ(layout_name(rows[5].label.replay->layout), "predicted");
    EXPECT_EQ(rows[5].label.replay->launch_nodes, 32u);
}

/** @brief Tests that a row names the SYCL it was measured on. */
TEST(Small_SushiRuntimeCatalog, TheSYCLRuntimeIsNamed)
{
    EXPECT_NE(SushiRuntimeCatalog().sycl_runtime(), "unknown");
}
