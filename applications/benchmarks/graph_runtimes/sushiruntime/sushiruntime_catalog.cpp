/**************************************************************************/
/* sushiruntime_catalog.cpp                                               */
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
 * @file sushiruntime_catalog.cpp
 * @brief Implements the list of rows SushiRuntime's side of the comparison measures.
 * @author Mustafa Garip
 */

#include "sushiruntime_catalog.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#if __has_include(<sycl/version.hpp>)
#include <sycl/version.hpp>
#endif

#include <SushiRuntime/api/runtime/advanced_controls.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/core/version.hpp>
#include <SushiRuntime/machine/device_description.hpp>

#include "row_plan.hpp"
#include "workload_runners.hpp"

namespace GraphRuntimes
{
    namespace
    {
        /** @brief Returns the factory of the runner of @p setup's workload. */
        std::function<std::unique_ptr<WorkloadRunner>()> factory_of(
            const RowSetup& setup, const std::optional<RebuildVariant>& variant)
        {
            switch (setup.workload.workload)
            {
                case Workload::Chain:
                    return [setup] { return make_chain_runner(setup); };
                case Workload::FanOut:
                    return [setup] { return make_fan_out_runner(setup); };
                case Workload::Wavefront:
                    return [setup] { return make_wavefront_runner(setup); };
                case Workload::Rebuild:
                    if (variant == RebuildVariant::Record)
                        return [setup] { return make_record_runner(setup); };
                    return [setup, kept = variant.value_or(RebuildVariant::Rebuild)]
                    {
                        return make_rebuild_runner(setup, kept);
                    };
                case Workload::Pipeline:
                    break;
            }
            return [setup] { return make_pipeline_runner(setup); };
        }

        /** @brief Returns the label of a SushiRuntime row. */
        CaseLabel label_of(const RowSetup& setup, const std::optional<RebuildVariant>& variant)
        {
            CaseLabel label;
            label.runtime = "sushiruntime";
            label.path = runtime_path_name(setup.path);
            label.variant = variant_column(variant);
            label.shape = setup.shape;
            label.memory = setup.memory;
            label.workload = setup.workload;
            return label;
        }

        /**
         * @brief Returns the layers SushiRuntime's rows run on, each with the reuse and rebuild
         *        variants, and the replay, which alone records, with the record variant too.
         */
        std::vector<PathRows> runtime_paths()
        {
            std::vector<PathRows> paths;
            for (const RuntimePath path : K_RUNTIME_PATHS)
            {
                std::vector<RebuildVariant> rebuilds{RebuildVariant::Reuse,
                                                     RebuildVariant::Rebuild};
                if (path == RuntimePath::Replay)
                    rebuilds.push_back(RebuildVariant::Record);
                paths.push_back({runtime_path_name(path), std::move(rebuilds)});
            }
            return paths;
        }
    } // namespace

    std::vector<RunnerCase> SushiRuntimeCatalog::cases(const RunOptions& options)
    {
        std::vector<RunnerCase> rows;
        for (const RowPlan& row : plan_rows(options, runtime_paths()))
        {
            RowSetup setup;
            setup.path = K_RUNTIME_PATHS[row.path];
            setup.memory = options.memory;
            setup.shape = row.shape;
            setup.workload = row.workload;
            rows.push_back({label_of(setup, row.variant), factory_of(setup, row.variant)});
        }
        return rows;
    }

    std::string SushiRuntimeCatalog::device()
    {
        SushiRuntime::Result<SushiRuntime::Runtime> runtime = SushiRuntime::Runtime::create();
        if (!runtime)
            return "no runtime: " + runtime.error().message;
        const std::vector<SushiRuntime::DeviceDescription> devices =
            runtime.value().advanced().devices();
        for (const SushiRuntime::DeviceDescription& description : devices)
            if (description.kind == SushiRuntime::DeviceKind::GPU)
                return description.name + " driver " + description.driver_version;
        return devices.empty() ? "no device" : devices.front().name;
    }

    std::string SushiRuntimeCatalog::runtime_version() const
    {
        return SUSHIRUNTIME_VERSION_STRING;
    }

    std::string SushiRuntimeCatalog::sycl_runtime() const
    {
#if defined(__LIBSYCL_MAJOR_VERSION) && defined(__SYCL_COMPILER_VERSION)
        return "DPC++ libsycl " + std::to_string(__LIBSYCL_MAJOR_VERSION) + "." +
               std::to_string(__LIBSYCL_MINOR_VERSION) + "." +
               std::to_string(__LIBSYCL_PATCH_VERSION) + " compiler " +
               std::to_string(__SYCL_COMPILER_VERSION);
#else
        return "unknown";
#endif
    }
} // namespace GraphRuntimes
