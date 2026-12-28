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
 * @brief Implements the queries over the table of the comparison's workloads, one row each.
 * @author Mustafa Garip
 */

#include "workload.hpp"

#include "workload_table.hpp"

namespace GraphRuntimes
{
    namespace
    {
        /** @brief Bounds the sizes one workload runs by default. */
        constexpr std::size_t K_MAX_TABLE_SIZES = 4;

        /** @brief Holds one size the table runs and the steps one sample takes at it. */
        struct TableSize
        {
            std::size_t size;  /**< N, W, G or the element count. */
            std::size_t steps; /**< Steps, or rebuild iterations, per sample. */
        };

        /** @brief Holds what the harness says of one workload; a new workload is one more row. */
        struct WorkloadFacts
        {
            Workload workload;                  /**< The workload. */
            const char* name;                   /**< Its name in options and the CSV. */
            bool per_node;                      /**< Whether rows report us per node. */
            bool rebuilds;                      /**< Whether rows rebuild per iteration. */
            bool side_by_side;                  /**< Whether two of its nodes may run at once. */
            std::size_t size_count;             /**< Sizes the table runs by default. */
            TableSize sizes[K_MAX_TABLE_SIZES]; /**< The first size_count hold them. */
        };

        /** @brief Lists every workload, W1 to W5, in table order. */
        constexpr WorkloadFacts K_WORKLOADS[] = {
            {Workload::Chain, "chain", true, false, false, 4,
             {{1, 100}, {16, 50}, {256, 10}, {1024, 5}}},
            {Workload::FanOut, "fan_out", false, false, true, 3, {{16, 10}, {64, 10}, {256, 10}}},
            {Workload::Wavefront, "wavefront", false, false, true, 2, {{8, 10}, {16, 10}}},
            {Workload::Rebuild, "rebuild", true, true, false, 2, {{16, 10}, {256, 10}}},
            {Workload::Pipeline, "pipeline", false, false, false, 1,
             {{std::size_t{1} << 20, 5}}},
        };
    } // namespace

    const char* workload_name(Workload workload) noexcept
    {
        return row_of(K_WORKLOADS, workload).name;
    }

    std::optional<Workload> parse_workload(const std::string& name)
    {
        for (const WorkloadFacts& facts : K_WORKLOADS)
            if (name == facts.name)
                return facts.workload;
        return std::nullopt;
    }

    std::vector<Workload> every_workload()
    {
        std::vector<Workload> workloads;
        for (const WorkloadFacts& facts : K_WORKLOADS)
            workloads.push_back(facts.workload);
        return workloads;
    }

    std::vector<WorkloadShape> default_shapes(Workload workload)
    {
        const WorkloadFacts& facts = row_of(K_WORKLOADS, workload);
        std::vector<WorkloadShape> shapes;
        for (std::size_t i = 0; i < facts.size_count; ++i)
            shapes.push_back({workload, facts.sizes[i].size, facts.sizes[i].steps});
        return shapes;
    }

    bool rebuilds_every_iteration(Workload workload) noexcept
    {
        return row_of(K_WORKLOADS, workload).rebuilds;
    }

    bool runs_nodes_side_by_side(Workload workload) noexcept
    {
        return row_of(K_WORKLOADS, workload).side_by_side;
    }

    const char* time_unit(Workload workload) noexcept
    {
        return row_of(K_WORKLOADS, workload).per_node ? "us_per_node" : "us_per_step";
    }

    double unit_divisor(const WorkloadShape& shape) noexcept
    {
        const double steps = static_cast<double>(shape.steps);
        if (row_of(K_WORKLOADS, shape.workload).per_node)
            return steps * static_cast<double>(shape.size);
        return steps;
    }
} // namespace GraphRuntimes
