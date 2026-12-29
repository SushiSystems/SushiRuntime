/**************************************************************************/
/* run_options.hpp                                                        */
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
 * @file run_options.hpp
 * @brief Declares the command-line options every program of the comparison takes.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "memory_kind.hpp"
#include "workload.hpp"

namespace GraphRuntimes
{
    /** @brief Holds what one program run measures and where it writes. */
    struct RunOptions
    {
        std::vector<Workload> workloads;    /**< Workloads to run; every one by default. */
        std::optional<std::size_t> size;    /**< One size in place of the default sizes. */
        std::optional<std::size_t> steps;   /**< Steps per sample in place of the defaults. */
        std::string path = "all";           /**< One path, such as replay or graph, or all. */
        std::string shape = "all";          /**< steps, each, or all. */
        std::string variant = "all";        /**< none, a rebuild variant's name, or all. */
        std::string layout = "raced";       /**< The layout of the replay rows, or all of them. */
        std::size_t launch_nodes = 16;      /**< Nodes a launch of several steps records at most. */
        MemoryKind memory = MemoryKind::Device; /**< Where every row's arrays live. */
        std::size_t samples = 15;           /**< Timed samples per row. */
        std::size_t warmups = 30;           /**< Untimed samples before them. */
        std::string csv = "graph_runtimes.csv"; /**< The result file rows are appended to. */
    };

    /** @brief Holds the parsed options, or the message that refused the command line. */
    struct ParsedOptions
    {
        RunOptions options; /**< The options, valid when error is empty. */
        std::string error;  /**< What was wrong with the command line, or empty. */
    };

    /** @brief Parses @p arguments, the command line without the program's name. */
    [[nodiscard]] ParsedOptions parse_run_options(const std::vector<std::string>& arguments);

    /** @brief Returns the usage text every program prints for --help or a refused option. */
    [[nodiscard]] std::string usage_text(const std::string& program);

    /** @brief Returns the shapes @p options runs for @p workload. */
    [[nodiscard]] std::vector<WorkloadShape> shapes_to_run(const RunOptions& options,
                                                           Workload workload);

    /** @brief Returns whether a filter holding @p chosen, a name or all, selects @p value. */
    [[nodiscard]] bool selects(const std::string& chosen, const std::string& value) noexcept;
} // namespace GraphRuntimes
