/**************************************************************************/
/* benchmark_driver.cpp                                                   */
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
 * @file benchmark_driver.cpp
 * @brief Implements the warm-up, timing, checking and reporting of every row of a program.
 * @author Mustafa Garip
 */

#include "benchmark_driver.hpp"

#include <chrono>
#include <cstdio>
#include <exception>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "csv_report.hpp"
#include "machine_facts.hpp"
#include "row_arguments.hpp"
#include "sample_statistics.hpp"
#include "sleep_probe.hpp"

namespace GraphRuntimes
{
    namespace
    {
        /** @brief Is the first argument that lists the rows' command lines and measures none. */
        constexpr const char* K_LIST_ROWS = "--list-rows";

        /** @brief Is how many sleeps the probe before each row times. */
        constexpr std::size_t K_PROBED_SLEEPS = 11;

        /** @brief Returns whether the path and shape filters of @p options select @p label. */
        bool selected(const CaseLabel& label, const RunOptions& options) noexcept
        {
            return selects(options.path, label.path) &&
                   selects(options.shape, call_shape_name(label.shape)) &&
                   selects(options.variant, label.variant);
        }

        /** @brief Measures one row; a throw from the runtime under measurement becomes a note. */
        RowResult measure(const RunnerCase& row, const RunOptions& options)
        {
            RowResult result;
            try
            {
                result.sleep_100us = median_sleep(K_PROBED_SLEEP, K_PROBED_SLEEPS);
                const std::unique_ptr<WorkloadRunner> runner = row.make();
                for (std::size_t i = 0; i < options.warmups; ++i)
                    if (runner->run_sample() != SampleStatus::Completed)
                    {
                        result.note = runner->failure();
                        return result;
                    }

                const double divisor = unit_divisor(row.label.workload);
                std::vector<double> samples;
                samples.reserve(options.samples);
                for (std::size_t i = 0; i < options.samples; ++i)
                {
                    const auto start = std::chrono::steady_clock::now();
                    const SampleStatus status = runner->run_sample();
                    const auto end = std::chrono::steady_clock::now();
                    if (status != SampleStatus::Completed)
                    {
                        result.note = runner->failure();
                        return result;
                    }
                    const double around =
                        std::chrono::duration<double, std::micro>(end - start).count();
                    samples.push_back(runner->timed_micros().value_or(around) / divisor);
                }
                result.statistics = summarize(std::move(samples));
                result.ran_path = runner->ran_path();
                result.recording = runner->recording();
                result.verified = runner->output_is_expected();
                if (!result.verified)
                    result.note = "output differs from the oracle " + runner->failure();
            }
            catch (const std::exception& error)
            {
                result.note = std::string("threw: ") + error.what();
            }
            return result;
        }

        /** @brief Prints one row on one line of standard output. */
        void print_row(const CaseLabel& label, const RowResult& result)
        {
            const std::string layout = label.replay ? layout_name(label.replay->layout) : "none";
            std::printf("%-12s %-9s %-9s %-7s %-6s %-10s %8zu %-10s  median %10.3f"
                        "  IQR %10.3f-%-10.3f p95 %10.3f %s %s%s\n",
                        label.runtime.c_str(), label.path.c_str(), result.ran_path.c_str(),
                        label.variant.c_str(), call_shape_name(label.shape),
                        workload_name(label.workload.workload), label.workload.size,
                        layout.c_str(),
                        result.statistics.median, result.statistics.lower_quartile,
                        result.statistics.upper_quartile, result.statistics.p95,
                        time_unit(label.workload.workload), result.verified ? "" : "UNVERIFIED ",
                        result.note.c_str());
            std::fflush(stdout);
        }
    } // namespace

    int run_benchmark(const std::string& program, const std::vector<std::string>& arguments,
                      CaseCatalog& catalog)
    {
        if (!arguments.empty() && (arguments[0] == "--help" || arguments[0] == "-h"))
        {
            std::printf("%s", usage_text(program).c_str());
            return 0;
        }
        const bool listing = !arguments.empty() && arguments[0] == K_LIST_ROWS;
        const ParsedOptions parsed = parse_run_options(
            listing ? std::vector<std::string>(arguments.begin() + 1, arguments.end())
                    : arguments);
        if (!parsed.error.empty())
        {
            std::fprintf(stderr, "%s: %s\n%s", program.c_str(), parsed.error.c_str(),
                         usage_text(program).c_str());
            return 2;
        }
        const RunOptions& options = parsed.options;
        if (listing)
        {
            for (const RunnerCase& row : catalog.cases(options))
                if (selected(row.label, options))
                    std::printf("%s\n",
                                row_arguments(row.label, options.samples, options.warmups)
                                    .c_str());
            return 0;
        }

        const CsvReport report(options.csv,
                               ProgramFacts{compiled_build_type(), catalog.sycl_runtime()},
                               &read_machine_facts);
        const std::string device = catalog.device();
        const std::string version = catalog.runtime_version();
        std::printf("%s on %s, %s; %zu samples after %zu warm-ups; rows to %s\n",
                    program.c_str(), device.c_str(), version.c_str(),
                    options.samples, options.warmups, options.csv.c_str());

        int exit_code = 0;
        for (const RunnerCase& row : catalog.cases(options))
        {
            if (!selected(row.label, options))
                continue;
            RowResult result = measure(row, options);
            result.device = device;
            result.runtime_version = version;
            print_row(row.label, result);
            if (!result.verified)
                exit_code = 1;
            if (!report.append(row.label, result))
            {
                std::fprintf(stderr, "%s: cannot write %s\n", program.c_str(),
                             options.csv.c_str());
                return 1;
            }
        }
        return exit_code;
    }
} // namespace GraphRuntimes
