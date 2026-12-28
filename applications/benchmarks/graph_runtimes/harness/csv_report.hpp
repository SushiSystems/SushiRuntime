/**************************************************************************/
/* csv_report.hpp                                                         */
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
 * @file csv_report.hpp
 * @brief Declares CsvReport, which appends the comparison's rows to one result file.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <string>

#include "machine_facts.hpp"
#include "recording_facts.hpp"
#include "runner_case.hpp"
#include "sample_statistics.hpp"

namespace GraphRuntimes
{
    /** @brief Version of the result file's columns; README.md lists every version. */
    constexpr int K_RESULT_FORMAT_VERSION = 4;

    /** @brief Holds what one measured row writes beside its label. */
    struct RowResult
    {
        SampleStatistics statistics; /**< The samples, in the workload's unit. */
        std::string ran_path;        /**< The path the runtime reported for the last sample. */
        RecordingFacts recording;    /**< What it said of the recording it replayed. */
        std::string device;          /**< The device and its driver, as the runtime names them. */
        std::string runtime_version; /**< The runtime's version. */
        double sleep_100us = 0.0;    /**< Median length, in us, of a 100 us sleep before the row. */
        bool verified = false;       /**< Whether the output equalled the oracle. */
        std::string note;            /**< A failure, or empty. */
    };

    /** @brief Holds what each row says of the program that measured it. */
    struct ProgramFacts
    {
        std::string build_type;   /**< The configuration the program was built in. */
        std::string sycl_runtime; /**< The SYCL implementation it runs on, or "none". */
    };

    /** @brief Returns the configuration this program was built in, or "unknown". */
    [[nodiscard]] std::string compiled_build_type();

    /**
     * @brief Appends rows to a CSV file that several programs share; a new file starts with its
     *        format version and the machine's facts as comment lines and the column line, and
     *        each row names the program's facts.
     */
    class CsvReport
    {
        public:
            /**
             * @brief Binds the report to @p path, the facts of the program its rows name and the
             *        reader of the machine's, which runs only when a row starts a new file.
             */
            CsvReport(std::string path, ProgramFacts program, MachineFacts (*read_machine)());

            /**
             * @brief Appends one row.
             * @return False when the file cannot be opened or written.
             */
            [[nodiscard]] bool append(const CaseLabel& label, const RowResult& result) const;

        private:
            std::string path_;               /**< The result file. */
            ProgramFacts program_;           /**< What each row says of the program. */
            MachineFacts (*read_machine_)(); /**< Reads what it says of the machine. */
    };
} // namespace GraphRuntimes
