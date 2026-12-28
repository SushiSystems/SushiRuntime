/**************************************************************************/
/* test_csv_report.cpp                                                    */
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
 * @file test_csv_report.cpp
 * @brief Tests the result file: its header, its appended rows and its text fields.
 * @author Mustafa Garip
 */

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "csv_report.hpp"

using namespace GraphRuntimes;

namespace
{
    /** @brief Returns a result file path of its own below the test's temporary folder. */
    std::filesystem::path fresh_file(const std::string& name)
    {
        const std::filesystem::path path =
            std::filesystem::path(::testing::TempDir()) / ("graph_runtimes_" + name + ".csv");
        std::filesystem::remove(path);
        return path;
    }

    /** @brief Returns the lines of the file at @p path. */
    std::vector<std::string> lines_of(const std::filesystem::path& path)
    {
        std::ifstream in(path);
        std::vector<std::string> lines;
        for (std::string line; std::getline(in, line);)
            lines.push_back(line);
        return lines;
    }

    /** @brief Counts the reads of the stated machine; one test reads it at a time. */
    std::size_t machine_reads = 0;

    /** @brief Returns a machine of stated facts and counts the read. */
    MachineFacts stated_machine()
    {
        ++machine_reads;
        return MachineFacts{"os", "cpu", "12", "on", "WDDM", "n/a"};
    }

    /** @brief Returns the facts of a program built in Release on a stated SYCL runtime. */
    ProgramFacts stated_program()
    {
        return ProgramFacts{"Release", "DPC++ 8.0.0"};
    }

    /** @brief Returns a verified result with a note. */
    RowResult result_noting(const std::string& note)
    {
        RowResult result;
        result.verified = true;
        result.note = note;
        return result;
    }
} // namespace

/** @brief Tests that a new file states its format version, the machine and the columns. */
TEST(Medium_CsvReport, ANewFileStartsWithItsVersionAndColumns)
{
    const std::filesystem::path path = fresh_file("header");
    const CsvReport report(path.string(), stated_program(), &stated_machine);

    ASSERT_TRUE(report.append(CaseLabel{}, result_noting("")));

    const std::vector<std::string> lines = lines_of(path);
    ASSERT_EQ(lines.size(), 9u);
    EXPECT_EQ(lines[0], "# format_version: 4");
    EXPECT_EQ(lines[2], "# processor: cpu");
    EXPECT_EQ(lines[5], "# driver_model: WDDM");
    EXPECT_EQ(lines[7].rfind("runtime,runtime_version,build_type,sycl_runtime,device,", 0), 0u);
    std::filesystem::remove(path);
}

/** @brief Tests that rows two programs append to one file each name their own program. */
TEST(Medium_CsvReport, EachRowNamesTheBuildAndTheSyclRuntimeOfItsProgram)
{
    const std::filesystem::path path = fresh_file("programs");
    const CsvReport runtime(path.string(), stated_program(), &stated_machine);
    const ProgramFacts contender_program{"RelWithDebInfo", "none"};
    const CsvReport contender(path.string(), contender_program, &stated_machine);

    ASSERT_TRUE(runtime.append(CaseLabel{}, result_noting("")));
    ASSERT_TRUE(contender.append(CaseLabel{}, result_noting("")));

    const std::vector<std::string> lines = lines_of(path);
    ASSERT_EQ(lines.size(), 10u);
    EXPECT_EQ(lines[8].rfind(",,Release,DPC++ 8.0.0,", 0), 0u);
    EXPECT_EQ(lines[9].rfind(",,RelWithDebInfo,none,", 0), 0u);
    std::filesystem::remove(path);
}

/** @brief Tests that a row has one field per column, also when it names a replay. */
TEST(Medium_CsvReport, AReplayRowHasOneFieldPerColumn)
{
    const std::filesystem::path path = fresh_file("columns");
    const CsvReport report(path.string(), stated_program(), &stated_machine);
    CaseLabel label;
    label.replay = ReplayChoice{{ReplayLayoutKind::Lanes, 4}, 32};

    ASSERT_TRUE(report.append(label, result_noting("")));

    const std::vector<std::string> lines = lines_of(path);
    ASSERT_EQ(lines.size(), 9u);
    EXPECT_EQ(std::count(lines[8].begin(), lines[8].end(), ','),
              std::count(lines[7].begin(), lines[7].end(), ','));
    EXPECT_NE(lines[8].find(",lanes_4,32,none,"), std::string::npos) << lines[8];
    std::filesystem::remove(path);
}

/** @brief Tests that the machine is read for the row that starts a file and for no other. */
TEST(Medium_CsvReport, TheMachineIsReadForTheFirstRowAlone)
{
    const std::filesystem::path path = fresh_file("reads");
    const CsvReport report(path.string(), stated_program(), &stated_machine);
    machine_reads = 0;

    ASSERT_TRUE(report.append(CaseLabel{}, result_noting("")));
    ASSERT_TRUE(report.append(CaseLabel{}, result_noting("")));

    EXPECT_EQ(machine_reads, 1u);
    std::filesystem::remove(path);
}

/** @brief Tests that a second row joins the file without a second header. */
TEST(Medium_CsvReport, ASecondRowIsAppendedWithoutASecondHeader)
{
    const std::filesystem::path path = fresh_file("append");
    const CsvReport report(path.string(), stated_program(), &stated_machine);

    ASSERT_TRUE(report.append(CaseLabel{}, result_noting("")));
    ASSERT_TRUE(report.append(CaseLabel{}, result_noting("")));

    EXPECT_EQ(lines_of(path).size(), 10u);
    std::filesystem::remove(path);
}

/** @brief Tests that a comma in a note is written as a space, so the row keeps its columns. */
TEST(Medium_CsvReport, ACommaInANoteBecomesASpace)
{
    const std::filesystem::path path = fresh_file("note");
    const CsvReport report(path.string(), stated_program(), &stated_machine);

    ASSERT_TRUE(report.append(CaseLabel{}, result_noting("one, two")));

    const std::string row = lines_of(path).back();
    EXPECT_EQ(row.substr(row.rfind(',') + 1), "one  two");
    std::filesystem::remove(path);
}
