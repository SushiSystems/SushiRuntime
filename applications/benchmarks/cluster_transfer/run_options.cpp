/**************************************************************************/
/* run_options.cpp                                                        */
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
 * @file run_options.cpp
 * @brief Implements the parsing of the cluster_transfer benchmark's command line.
 * @author Mustafa Garip
 */

#include "run_options.hpp"

#include <algorithm>
#include <charconv>
#include <iterator>
#include <optional>
#include <string_view>

namespace ClusterTransfer
{
    namespace
    {
        /** @brief Reads a whole number from @p lowest to @p highest, or nothing. */
        std::optional<std::size_t> parse_count(std::string_view text, std::size_t lowest,
                                               std::size_t highest)
        {
            std::size_t value = 0;
            const char* const end = text.data() + text.size();
            const std::from_chars_result read = std::from_chars(text.data(), end, value);
            if (read.ec != std::errc() || read.ptr != end || value < lowest || value > highest)
                return std::nullopt;
            return value;
        }

        /** @brief Reads the numbers of @p text, which commas separate, into @p mebibytes. */
        bool parse_sizes(std::string_view text, std::vector<std::size_t>& mebibytes)
        {
            mebibytes.clear();
            for (std::size_t begin = 0; begin <= text.size();)
            {
                const std::size_t end = std::min(text.find(',', begin), text.size());
                const std::optional<std::size_t> size =
                    parse_count(text.substr(begin, end - begin), 1, 65536);
                if (!size)
                    return false;
                mebibytes.push_back(*size);
                begin = end + 1;
            }
            return true;
        }

        /** @brief Stores a whole number in @p target when it lies between the two bounds. */
        template <typename Target>
        bool store_count(std::string_view text, std::size_t lowest, std::size_t highest,
                         Target& target)
        {
            const std::optional<std::size_t> value = parse_count(text, lowest, highest);
            if (value)
                target = Target(*value);
            return value.has_value();
        }

        /** @brief Describes one option: its name, its help line and how its value is stored. */
        struct Option
        {
            const char* name;    /**< The option as typed, with its two dashes. */
            const char* meaning; /**< The line the usage text has for it. */

            /** @brief Stores @p value in @p options; returns false when the value is refused. */
            bool (*apply)(const std::string& value, RunOptions& options);
        };

        /** @brief Lists every option; each takes one value. */
        const Option K_OPTIONS[] = {
            {"--listen", "HOST:PORT the worker connects to (127.0.0.1:5555)",
             [](const std::string& value, RunOptions& options)
             {
                 const auto parsed = SushiRuntime::Distributed::Endpoint::parse(value);
                 options.listen = parsed.endpoint;
                 return parsed.is_ok();
             }},
            {"--secret-file", "file of at least 32 bytes the worker holds too (none)",
             [](const std::string& value, RunOptions& options)
             {
                 options.secret_file = value;
                 return !value.empty();
             }},
            {"--wait-s", "seconds the worker may take to register (120)",
             [](const std::string& value, RunOptions& options)
             {
                 return store_count(value, 1, 86400, options.worker_wait);
             }},
            {"--mib", "buffer sizes in MiB, separated by commas (4,64,256)",
             [](const std::string& value, RunOptions& options)
             {
                 return parse_sizes(value, options.mebibytes);
             }},
            {"--memory", "device or shared, where the master's buffers live (device)",
             [](const std::string& value, RunOptions& options)
             {
                 options.memory = value == "shared" ? SushiRuntime::Residency::Shared
                                                    : SushiRuntime::Residency::Device;
                 return value == "shared" || value == "device";
             }},
            {"--samples", "timed samples of each case (15)",
             [](const std::string& value, RunOptions& options)
             {
                 return store_count(value, 1, 100000, options.samples);
             }},
            {"--warmup", "untimed samples before them (3)",
             [](const std::string& value, RunOptions& options)
             {
                 return store_count(value, 0, 100000, options.warm_ups);
             }},
            {"--results", "file the report is also written to (none)",
             [](const std::string& value, RunOptions& options)
             {
                 options.results = value;
                 return !value.empty();
             }},
        };
    } // namespace

    ParsedOptions parse_run_options(const std::vector<std::string>& arguments)
    {
        ParsedOptions parsed;
        for (std::size_t index = 0; index < arguments.size(); index += 2)
        {
            const std::string& name = arguments[index];
            const Option* const option =
                std::find_if(std::begin(K_OPTIONS), std::end(K_OPTIONS),
                             [&name](const Option& known) { return name == known.name; });
            if (option == std::end(K_OPTIONS))
                parsed.error = "unknown option '" + name + "'";
            else if (index + 1 == arguments.size())
                parsed.error = name + " needs a value";
            else if (!option->apply(arguments[index + 1], parsed.options))
                parsed.error = name + " does not take '" + arguments[index + 1] + "'";
            if (!parsed.error.empty())
                return parsed;
        }
        return parsed;
    }

    std::string usage_text()
    {
        std::string text = "usage: sr_cluster_transfer [--option value]...\n";
        for (const Option& option : K_OPTIONS)
            text += std::string("  ") + option.name + "  " + option.meaning + "\n";
        return text;
    }
} // namespace ClusterTransfer
