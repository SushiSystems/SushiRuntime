/**************************************************************************/
/* contender_catalog.cpp                                                  */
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
 * @file contender_catalog.cpp
 * @brief Implements the list of rows one contender runtime measures.
 * @author Mustafa Garip
 */

#include "contender_catalog.hpp"

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "row_plan.hpp"
#include "run_options.hpp"

namespace GraphRuntimes
{
    namespace
    {
        /** @brief Returns the label of a contender row. */
        CaseLabel label_of(const std::string& runtime, const std::string& path,
                           MemoryKind memory, const RowPlan& row)
        {
            CaseLabel label;
            label.runtime = runtime;
            label.path = path;
            label.variant = variant_column(row.variant);
            label.shape = row.shape;
            label.memory = memory;
            label.workload = row.workload;
            return label;
        }

        /** @brief Returns @p path's factory of @p variant's rows, or its stepped one. */
        const ContenderFactory& factory_of(const ContenderPath& path,
                                           const std::optional<RebuildVariant>& variant)
        {
            if (variant)
                for (const auto& [rebuild, factory] : path.rebuilds)
                    if (rebuild == *variant)
                        return factory;
            return path.stepped;
        }

        /** @brief Returns the rows each of @p paths offers, without their factories. */
        std::vector<PathRows> rows_of(const std::vector<ContenderPath>& paths)
        {
            std::vector<PathRows> rows;
            for (const ContenderPath& path : paths)
            {
                PathRows offered;
                offered.name = path.name;
                for (const auto& rebuild : path.rebuilds)
                    offered.rebuilds.push_back(rebuild.first);
                rows.push_back(std::move(offered));
            }
            return rows;
        }
    } // namespace

    ContenderCatalog::ContenderCatalog(std::string runtime, std::string version,
                                       std::vector<ContenderPath> paths, DeviceName device_name)
        : runtime_(std::move(runtime)), version_(std::move(version)), paths_(std::move(paths)),
          device_name_(std::move(device_name))
    {

    }

    std::vector<RunnerCase> ContenderCatalog::cases(const RunOptions& options)
    {
        std::vector<RunnerCase> cases;
        for (const RowPlan& row : plan_rows(options, rows_of(paths_)))
        {
            const ContenderPath& path = paths_[row.path];
            ContenderRow bound;
            bound.memory = options.memory;
            bound.shape = row.shape;
            bound.workload = row.workload;
            const ContenderFactory& factory = factory_of(path, row.variant);
            cases.push_back({label_of(runtime_, path.name, options.memory, row),
                             [factory, bound] { return factory(bound); }});
        }
        return cases;
    }

    std::string ContenderCatalog::device()
    {
        return device_name_();
    }

    std::string ContenderCatalog::runtime_version() const
    {
        return version_;
    }

    std::string ContenderCatalog::sycl_runtime() const
    {
        return "none";
    }
} // namespace GraphRuntimes
