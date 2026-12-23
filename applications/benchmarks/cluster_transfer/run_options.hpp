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
 * @brief Declares the command-line options of the cluster_transfer benchmark's master.
 * @author Mustafa Garip
 * @see applications/benchmarks/cluster_transfer/README.md
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <string>
#include <vector>

#include <SushiRuntime/api/data/residency.hpp>
#include <SushiRuntime/transport/endpoint.hpp>

namespace ClusterTransfer
{
    /** @brief Holds where the master listens, what it measures and where it writes. */
    struct RunOptions
    {
        /** @brief `--listen`: where the worker connects. */
        SushiRuntime::Distributed::Endpoint listen{"127.0.0.1", 5555};

        /** @brief `--secret-file`: the cluster's secret; empty for none. */
        std::filesystem::path secret_file;

        /** @brief `--wait-s`: how long the worker may take to register. */
        std::chrono::seconds worker_wait{120};

        /** @brief `--mib`: the buffer sizes to measure, in MiB. */
        std::vector<std::size_t> mebibytes{4, 64, 256};

        /** @brief `--memory`: where the master's two buffers live. */
        SushiRuntime::Residency memory = SushiRuntime::Residency::Device;

        /** @brief `--samples`: the timed samples of each case. */
        std::size_t samples = 15;

        /** @brief `--warmup`: the untimed samples before them. */
        std::size_t warm_ups = 3;

        /** @brief `--results`: a file the report is also written to; empty for none. */
        std::filesystem::path results;
    };

    /** @brief Holds the parsed options, or the message that refused the command line. */
    struct ParsedOptions
    {
        RunOptions options; /**< The options, valid when error is empty. */
        std::string error;  /**< What was wrong with the command line, or empty. */
    };

    /** @brief Parses @p arguments, the command line without the program's name. */
    [[nodiscard]] ParsedOptions parse_run_options(const std::vector<std::string>& arguments);

    /** @brief Returns the options with their defaults, one per line. */
    [[nodiscard]] std::string usage_text();
} // namespace ClusterTransfer
