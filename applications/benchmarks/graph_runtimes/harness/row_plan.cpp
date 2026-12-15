/**************************************************************************/
/* row_plan.cpp                                                           */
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
 * @file row_plan.cpp
 * @brief Implements plan_rows() and variant_column().
 * @author Mustafa Garip
 */

#include "row_plan.hpp"

namespace GraphRuntimes
{
    std::vector<RowPlan> plan_rows(const RunOptions& options, const std::vector<PathRows>& paths)
    {
        std::vector<RowPlan> rows;
        for (const Workload workload : options.workloads)
            for (const WorkloadShape& shape : shapes_to_run(options, workload))
                for (std::size_t path = 0; path < paths.size(); ++path)
                {
                    RowPlan row;
                    row.path = path;
                    row.workload = shape;
                    if (rebuilds_every_iteration(workload))
                    {
                        row.shape = CallShape::Each;
                        for (const RebuildVariant variant : paths[path].rebuilds)
                        {
                            row.variant = variant;
                            rows.push_back(row);
                        }
                        continue;
                    }
                    for (const CallShape call : {CallShape::Steps, CallShape::Each})
                    {
                        row.shape = call;
                        rows.push_back(row);
                    }
                }
        return rows;
    }

    const char* variant_column(const std::optional<RebuildVariant>& variant) noexcept
    {
        return variant ? rebuild_variant_name(*variant) : "none";
    }
} // namespace GraphRuntimes
