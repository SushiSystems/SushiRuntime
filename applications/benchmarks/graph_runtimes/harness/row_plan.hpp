/**************************************************************************/
/* row_plan.hpp                                                           */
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
 * @file row_plan.hpp
 * @brief Declares plan_rows(), the rows each path of one runtime measures, in the order they run.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include "call_shape.hpp"
#include "rebuild_variant.hpp"
#include "run_options.hpp"
#include "workload.hpp"

namespace GraphRuntimes
{
    /** @brief Names one path of a runtime and the rebuild variants it measures. */
    struct PathRows
    {
        std::string name;                     /**< The path, such as replay or graph. */
        std::vector<RebuildVariant> rebuilds; /**< Rebuild variants; none gives no rebuild row. */
    };

    /** @brief Names one row: its path, its rebuild variant, its call shape and its workload. */
    struct RowPlan
    {
        std::size_t path = 0;                  /**< Index of its path in the list given. */
        std::optional<RebuildVariant> variant; /**< Set on a rebuild row alone. */
        CallShape shape = CallShape::Steps;    /**< How a sample submits and waits. */
        WorkloadShape workload;                /**< The workload, its size and its steps. */
    };

    /**
     * @brief Returns the rows of @p paths for every workload and size @p options select: a
     *        rebuild row per variant in the each shape, and every other workload in both shapes.
     * @return Rows workload by workload, size by size, then path by path.
     */
    [[nodiscard]] std::vector<RowPlan> plan_rows(const RunOptions& options,
                                                 const std::vector<PathRows>& paths);

    /** @brief Returns a row's variant column: the variant's name, or none outside rebuild. */
    [[nodiscard]] const char* variant_column(const std::optional<RebuildVariant>& variant) noexcept;
} // namespace GraphRuntimes
