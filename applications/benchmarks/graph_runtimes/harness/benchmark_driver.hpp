/**************************************************************************/
/* benchmark_driver.hpp                                                   */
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
 * @file benchmark_driver.hpp
 * @brief Declares CaseCatalog, a program's list of rows, and run_benchmark, which measures them.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <string>
#include <vector>

#include "run_options.hpp"
#include "runner_case.hpp"

namespace GraphRuntimes
{
    /** @brief Lists the rows one runtime's program can measure; one type per runtime. */
    class CaseCatalog
    {
        public:
            virtual ~CaseCatalog() = default;

            /** @brief Returns the rows of every workload and shape @p options selects. */
            [[nodiscard]] virtual std::vector<RunnerCase> cases(const RunOptions& options) = 0;

            /** @brief Returns the device the rows run on and its driver; called once. */
            [[nodiscard]] virtual std::string device() = 0;

            /** @brief Returns the version of the runtime under measurement. */
            [[nodiscard]] virtual std::string runtime_version() const = 0;

            /** @brief Returns the SYCL implementation the program runs on, or "none". */
            [[nodiscard]] virtual std::string sycl_runtime() const = 0;
    };

    /**
     * @brief Parses @p arguments, measures every row @p catalog lists for them, prints each and
     *        appends it to the result file.
     * @return 0 when every row ran and matched its oracle, 1 when one did not, 2 for a refused
     *         command line.
     */
    [[nodiscard]] int run_benchmark(const std::string& program,
                                    const std::vector<std::string>& arguments,
                                    CaseCatalog& catalog);
} // namespace GraphRuntimes
