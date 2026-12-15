/**************************************************************************/
/* test_workload_table.cpp                                                */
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
 * @file test_workload_table.cpp
 * @brief Tests that row_of() finds the row of each workload in a table.
 * @see tests/applications/benchmarks/graph_runtimes/harness/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include "workload.hpp"
#include "workload_table.hpp"

using namespace GraphRuntimes;

namespace
{
    /** @brief Holds a workload and a number that tells its row apart. */
    struct NumberedRow
    {
        Workload workload; /**< The workload. */
        int number;        /**< The row's own number. */
    };

    /** @brief Lists three workloads, each with its own number. */
    constexpr NumberedRow K_ROWS[] = {
        {Workload::Chain, 1},
        {Workload::FanOut, 2},
        {Workload::Pipeline, 3},
    };
} // namespace

/** @brief Tests that the first, a middle and the last row are each found by their workload. */
TEST(Small_WorkloadTable, RowOfFindsTheRowOfItsWorkload)
{
    EXPECT_EQ(row_of(K_ROWS, Workload::Chain).number, 1);
    EXPECT_EQ(row_of(K_ROWS, Workload::FanOut).number, 2);
    EXPECT_EQ(row_of(K_ROWS, Workload::Pipeline).number, 3);
}
