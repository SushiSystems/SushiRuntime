/**************************************************************************/
/* result_sheet.cpp                                                       */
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
 * @file result_sheet.cpp
 * @brief Implements the report of the cluster_transfer benchmark.
 * @author Mustafa Garip
 */

#include "result_sheet.hpp"

#include <cstdio>

namespace ClusterTransfer
{
    ResultSheet::ResultSheet(const std::filesystem::path& file) : has_file_(!file.empty())
    {
        if (has_file_)
            file_.open(file, std::ios::trunc);
    }

    bool ResultSheet::is_complete() const
    {
        return !has_file_ || file_.good();
    }

    void ResultSheet::note(const std::string& text)
    {
        write_line("# " + text);
    }

    void ResultSheet::figure(const std::string& name, double value, const char* unit)
    {
        char number[64] = {};
        std::snprintf(number, sizeof(number), "%.4g", value);
        write_line(name + " " + number + " " + unit);
    }

    void ResultSheet::write_line(const std::string& line)
    {
        std::printf("%s\n", line.c_str());
        std::fflush(stdout);
        if (has_file_)
            file_ << line << '\n' << std::flush;
    }
} // namespace ClusterTransfer
