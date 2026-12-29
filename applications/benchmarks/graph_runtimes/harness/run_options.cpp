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
 * @brief Implements the parsing of the comparison's command-line options.
 * @author Mustafa Garip
 */

#include "run_options.hpp"

#include <cerrno>
#include <cstdlib>

#include "replay_choice.hpp"

namespace GraphRuntimes
{
    namespace
    {
        /** @brief Parses @p text as a positive count into @p out; false when it is not one. */
        bool parse_count(const std::string& text, std::size_t& out)
        {
            if (text.empty())
                return false;
            char* end = nullptr;
            errno = 0;
            const unsigned long long value = std::strtoull(text.c_str(), &end, 10);
            if (errno != 0 || end == nullptr || *end != '\0' || value == 0)
                return false;
            out = static_cast<std::size_t>(value);
            return true;
        }

        /** @brief Applies one option and its value to @p options; returns the error or empty. */
        std::string apply(RunOptions& options, const std::string& name, const std::string& value)
        {
            std::size_t count = 0;
            if (name == "--workload")
            {
                if (value == "all")
                {
                    options.workloads = every_workload();
                    return {};
                }
                const std::optional<Workload> workload = parse_workload(value);
                if (!workload)
                    return "unknown workload '" + value + "'";
                options.workloads = {*workload};
                return {};
            }
            if (name == "--size" || name == "--steps" || name == "--samples" ||
                name == "--warmup" || name == "--launch-nodes")
            {
                if (name != "--warmup" && !parse_count(value, count))
                    return name + " needs a positive count, not '" + value + "'";
                if (name == "--warmup" && value != "0" && !parse_count(value, count))
                    return "--warmup needs a count, not '" + value + "'";
                if (name == "--size")
                    options.size = count;
                else if (name == "--steps")
                    options.steps = count;
                else if (name == "--samples")
                    options.samples = count;
                else if (name == "--launch-nodes")
                    options.launch_nodes = count;
                else
                    options.warmups = count;
                return {};
            }
            if (name == "--path")
                options.path = value;
            else if (name == "--variant")
                options.variant = value;
            else if (name == "--shape" && (value == "steps" || value == "each" || value == "all"))
                options.shape = value;
            else if (name == "--layout" && (value == "all" || parse_layout(value)))
                options.layout = value;
            else if (name == "--memory" && (value == "device" || value == "shared"))
                options.memory = value == "device" ? MemoryKind::Device : MemoryKind::Shared;
            else if (name == "--csv")
                options.csv = value;
            else
                return "unknown option or value '" + name + " " + value + "'";
            return {};
        }
    } // namespace

    ParsedOptions parse_run_options(const std::vector<std::string>& arguments)
    {
        ParsedOptions parsed;
        parsed.options.workloads = every_workload();
        for (std::size_t i = 0; i < arguments.size(); i += 2)
        {
            if (i + 1 >= arguments.size())
            {
                parsed.error = arguments[i] + " needs a value";
                return parsed;
            }
            parsed.error = apply(parsed.options, arguments[i], arguments[i + 1]);
            if (!parsed.error.empty())
                return parsed;
        }
        return parsed;
    }

    std::string usage_text(const std::string& program)
    {
        return "usage: " + program +
               " [--workload chain|fan_out|wavefront|rebuild|pipeline|all] [--size N]"
               " [--steps S] [--path NAME|all] [--shape steps|each|all]"
               " [--variant none|reuse|update|rebuild|record|handed|all] [--memory device|shared]"
               " [--layout raced|predicted|every_edge|one_lane|lanes_K|all] [--launch-nodes N]"
               " [--samples N] [--warmup N] [--csv FILE]\n"
               "       " + program + " --list-rows [options]: one line of options per row\n";
    }

    std::vector<WorkloadShape> shapes_to_run(const RunOptions& options, Workload workload)
    {
        std::vector<WorkloadShape> shapes = default_shapes(workload);
        if (options.size)
            shapes = {WorkloadShape{workload, *options.size, shapes.front().steps}};
        if (options.steps)
            for (WorkloadShape& shape : shapes)
                shape.steps = *options.steps;
        return shapes;
    }

    bool selects(const std::string& chosen, const std::string& value) noexcept
    {
        return chosen == "all" || chosen == value;
    }
} // namespace GraphRuntimes
