/**************************************************************************/
/* workload.cpp                                                           */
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
 * @file workload.cpp
 * @brief Implements the names, default sizes and units of the comparison's workloads.
 * @author Mustafa Garip
 */

#include "workload.hpp"

namespace GraphRuntimes
{
    namespace
    {
        /** @brief Pairs a workload with its command-line name. */
        struct NamedWorkload
        {
            Workload workload; /**< The workload. */
            const char* name;  /**< Its name. */
        };

        /** @brief Lists every workload with its name, in table order. */
        constexpr NamedWorkload K_NAMES[] = {
            {Workload::Chain, "chain"},
            {Workload::FanOut, "fan_out"},
            {Workload::Wavefront, "wavefront"},
            {Workload::Rebuild, "rebuild"},
            {Workload::Pipeline, "pipeline"},
        };
    } // namespace

    const char* workload_name(Workload workload) noexcept
    {
        for (const NamedWorkload& named : K_NAMES)
            if (named.workload == workload)
                return named.name;
        return "unknown";
    }

    std::optional<Workload> parse_workload(const std::string& name)
    {
        for (const NamedWorkload& named : K_NAMES)
            if (name == named.name)
                return named.workload;
        return std::nullopt;
    }

    std::vector<Workload> every_workload()
    {
        std::vector<Workload> workloads;
        for (const NamedWorkload& named : K_NAMES)
            workloads.push_back(named.workload);
        return workloads;
    }

    std::vector<WorkloadShape> default_shapes(Workload workload)
    {
        switch (workload)
        {
            case Workload::Chain:
                return {{workload, 1, 100}, {workload, 16, 50}, {workload, 256, 10},
                        {workload, 1024, 5}};
            case Workload::FanOut:
                return {{workload, 16, 10}, {workload, 64, 10}, {workload, 256, 10}};
            case Workload::Wavefront:
                return {{workload, 8, 10}, {workload, 16, 10}};
            case Workload::Rebuild:
                return {{workload, 16, 10}, {workload, 256, 10}};
            case Workload::Pipeline:
                break;
        }
        return {{Workload::Pipeline, std::size_t{1} << 20, 5}};
    }

    std::size_t nodes_per_step(const WorkloadShape& shape) noexcept
    {
        switch (shape.workload)
        {
            case Workload::Chain:
            case Workload::Rebuild:
                return shape.size;
            case Workload::FanOut:
                return shape.size + 1;
            case Workload::Wavefront:
                return shape.size * shape.size;
            case Workload::Pipeline:
                break;
        }
        return K_PIPELINE_STAGES;
    }

    const char* time_unit(Workload workload) noexcept
    {
        switch (workload)
        {
            case Workload::Chain:
            case Workload::Rebuild:
                return "us_per_node";
            case Workload::FanOut:
            case Workload::Wavefront:
            case Workload::Pipeline:
                break;
        }
        return "us_per_step";
    }

    double unit_divisor(const WorkloadShape& shape) noexcept
    {
        const double steps = static_cast<double>(shape.steps);
        switch (shape.workload)
        {
            case Workload::Chain:
            case Workload::Rebuild:
                return steps * static_cast<double>(shape.size);
            case Workload::FanOut:
            case Workload::Wavefront:
            case Workload::Pipeline:
                break;
        }
        return steps;
    }
} // namespace GraphRuntimes
