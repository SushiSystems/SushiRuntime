/**************************************************************************/
/* workload_table.hpp                                                     */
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
 * @file workload_table.hpp
 * @brief Defines row_of(), which finds the row of a workload in a table of one row per workload.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <cstddef>
#include <cstdio>
#include <cstdlib>

#include "workload.hpp"

namespace GraphRuntimes
{
    /**
     * @brief Returns the row of @p workload in @p rows; a workload with no row is a table left
     *        short when the workload was added, and stops the program naming its number.
     * @tparam Row A type with a member `workload`, one row per workload.
     */
    template <class Row, std::size_t N>
    [[nodiscard]] const Row& row_of(const Row (&rows)[N], Workload workload) noexcept
    {
        for (const Row& row : rows)
            if (row.workload == workload)
                return row;
        std::fprintf(stderr, "Workload %d has no row in its table.\n", static_cast<int>(workload));
        std::abort();
    }
} // namespace GraphRuntimes
