/**************************************************************************/
/* test_result_sheet.cpp                                                  */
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
 * @file test_result_sheet.cpp
 * @brief Tests the report of the cluster_transfer benchmark and the file it is copied to.
 * @see tests/applications/benchmarks/cluster_transfer/README.md
 * @author Mustafa Garip
 */

#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

#include <gtest/gtest.h>

#include "result_sheet.hpp"

using namespace ClusterTransfer;

namespace
{
    /** @brief Returns the text of the file at @p path. */
    std::string text_of(const std::filesystem::path& path)
    {
        std::ostringstream text;
        text << std::ifstream(path).rdbuf();
        return text.str();
    }
} // namespace

/** @brief Tests that the file holds the notes and the figures in the order they were written. */
TEST(Medium_ClusterTransferSheet, TheFileHoldsEachLineOfTheReport)
{
    const std::filesystem::path file =
        std::filesystem::path(::testing::TempDir()) / "cluster_transfer_sheet.txt";
    {
        ResultSheet sheet(file);
        sheet.note("worker: node");
        sheet.figure("4MiB.output.median", 12.3456, "ms");
        EXPECT_TRUE(sheet.is_complete());
    }

    EXPECT_EQ(text_of(file), "# worker: node\n4MiB.output.median 12.35 ms\n");
    std::filesystem::remove(file);
}

/** @brief Tests that a file that cannot be opened leaves the report incomplete. */
TEST(Medium_ClusterTransferSheet, AFileThatCannotBeWrittenIsReported)
{
    const ResultSheet sheet(std::filesystem::path(::testing::TempDir()) / "absent" / "sheet.txt");

    EXPECT_FALSE(sheet.is_complete());
}

/** @brief Tests that a report without a file is complete. */
TEST(Small_ClusterTransferSheet, AReportWithoutAFileIsComplete)
{
    EXPECT_TRUE(ResultSheet({}).is_complete());
}
