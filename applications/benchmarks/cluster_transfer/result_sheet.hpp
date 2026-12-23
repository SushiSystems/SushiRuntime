/**************************************************************************/
/* result_sheet.hpp                                                       */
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
 * @file result_sheet.hpp
 * @brief Declares where the cluster_transfer benchmark writes its report.
 * @author Mustafa Garip
 * @see applications/benchmarks/cluster_transfer/README.md
 */

#pragma once

#include <filesystem>
#include <fstream>
#include <string>

namespace ClusterTransfer
{
    /** @brief Writes the report to standard output and, when one is named, to a file. */
    class ResultSheet final
    {
        public:
            /** @brief Replaces @p file with an empty report; an empty path names none. */
            explicit ResultSheet(const std::filesystem::path& file);

            /** @brief Returns whether every line so far reached the file, or there is none. */
            [[nodiscard]] bool is_complete() const;

            /** @brief Writes a fact about the run as `# <text>`. */
            void note(const std::string& text);

            /** @brief Writes a figure as `<name> <value> <unit>`. */
            void figure(const std::string& name, double value, const char* unit);

        private:
            /** @brief Writes one line to both places. */
            void write_line(const std::string& line);

            /// @brief The file, open only when one was named.
            std::ofstream file_;

            /// @brief Whether a file was named.
            bool has_file_;
    };
} // namespace ClusterTransfer
